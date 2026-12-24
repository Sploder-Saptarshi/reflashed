// Makes every 32-bit value (pointer or integer, so Atoms too) that is live across a call visible to MMgc's
// conservative stack scan.
//
// In wasm, values that a function keeps in locals are not in linear memory, so a collection inside a call
// can't see them and may free objects that the caller still uses (found with greedy GC: AvmCore's own
// constructor crashed). Each such value is stored (volatile) once, right after its definition, into a slot of
// the function's frame in linear memory that it owns for as long as it lives. That is cheaper than storing
// before every call: in AIR's interpreter loop most of them are set up once outside the loop. Values that
// never live at the same time share slots.
//
//   opt -load-pass-plugin=./GcSpill.so -passes=gc-spill in.ll -o out.ll     (wasm32 IR, before llc)
//
// GCSPILL_SAFE=<file>: functions that can never collect (native/retarget/gc_graph.py); calls to them need no
// spills.
//
// GCSPILL_SKIP=<file>: functions left alone altogether (native/retarget/no-spill.txt).
#include "llvm/ADT/BitVector.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/IR/CFG.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/PassManager.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Support/raw_ostream.h"
#include <fstream>
#include <string>
#include <vector>
using namespace llvm;

namespace {

StringSet<> readNames(const char *setting) {
  StringSet<> names;
  if (const char *path = getenv(setting)) {
    std::ifstream file(path);
    for (std::string line; std::getline(file, line);) {
      if (!line.empty()) {
        names.insert(line);
      }
    }
  }
  return names;
}

bool canHoldObject(const Value *value) {
  if (isa<AllocaInst>(value) || !(isa<Instruction>(value) || isa<Argument>(value))) {
    return false;
  }
  return value->getType()->isPointerTy() || value->getType()->isIntegerTy(32);
}

bool isRuntimeFunction(StringRef name) {
  static const StringSet<> names = {"memcpy",      "memset",      "memmove",    "memcmp",
                                    "strlen",      "setjmp",      "saveSetjmp", "testSetjmp",
                                    "getTempRet0", "setTempRet0", "longjmp",    "__wasm_longjmp"};
  return names.contains(name) || name.starts_with("llvm.") || name.starts_with("m_");
}

bool canCollect(const Instruction &instruction, const StringSet<> &safeFunctions) {
  auto *call = dyn_cast<CallBase>(&instruction);
  if (!call || call->isInlineAsm() || isa<IntrinsicInst>(call)) {
    return false;
  }
  const Function *callee = call->getCalledFunction();
  return !callee || !(isRuntimeFunction(callee->getName()) || safeFunctions.contains(callee->getName()));
}

// Which of a function's values are live where. The values are numbered: those that can hold an object
class Liveness {
public:
  explicit Liveness(Function &function) {
    for (Argument &argument : function.args()) {
      number(&argument);
    }
    for (BasicBlock &block : function) {
      blockNumbers[&block] = blocks.size();
      blocks.push_back({&block});
      for (Instruction &instruction : block) {
        number(&instruction);
      }
    }
    for (Block &block : blocks) {
      for (BitVector *set : {&block.used, &block.defined, &block.definedByPhis, &block.usedByNextPhis,
                             &block.liveIn, &block.liveOut}) {
        set->resize(values.size());
      }
    }
    for (Block &block : blocks) {
      findUses(block);
    }
    findLiveSets();
  }

  std::vector<Value *> values;

  // -1: it isn't one of them
  int numberOf(const Value *value) const {
    auto found = numbers.find(value);
    return found == numbers.end() ? -1 : int(found->second);
  }

  unsigned blockCount() const { return blocks.size(); }

  BasicBlock *blockAt(unsigned index) const { return blocks[index].block; }

  // From the block's end to its beginning. `visit` gets what is live after each instruction, without its own
  // result. Returns what is live at the beginning, after the phis' definitions
  BitVector walkBackwards(unsigned index, function_ref<void(Instruction &, const BitVector &)> visit) const {
    BitVector live = blocks[index].liveOut;
    for (Instruction &instruction : reverse(*blocks[index].block)) {
      int own = numberOf(&instruction);
      if (own >= 0) {
        live.reset(own);
      }
      visit(instruction, live);
      if (isa<PHINode>(instruction)) {
        continue;
      }
      for (Value *operand : instruction.operands()) {
        int used = numberOf(operand);
        if (used >= 0) {
          live.set(used);
        }
      }
    }
    return live;
  }

private:
  struct Block {
    BasicBlock *block;
    BitVector used = {}, defined = {}, definedByPhis = {};
    BitVector usedByNextPhis = {};  // by phis of the blocks after it, along the edge from here
    BitVector liveIn = {}, liveOut = {};
  };

  void number(Value *value) {
    if (canHoldObject(value)) {
      numbers[value] = values.size();
      values.push_back(value);
    }
  }

  void findUses(Block &block) {
    if (&block == &blocks.front()) {
      for (Argument &argument : block.block->getParent()->args()) {
        define(block.defined, &argument);
      }
    }
    for (Instruction &instruction : *block.block) {
      if (auto *phi = dyn_cast<PHINode>(&instruction)) {
        for (unsigned i = 0; i < phi->getNumIncomingValues(); i++) {
          define(blocks[blockNumbers[phi->getIncomingBlock(i)]].usedByNextPhis, phi->getIncomingValue(i));
        }
        define(block.definedByPhis, phi);
      } else {
        for (Value *operand : instruction.operands()) {
          int used = numberOf(operand);
          if (used >= 0 && !block.defined.test(used)) {
            block.used.set(used);
          }
        }
      }
      define(block.defined, &instruction);
    }
  }

  void define(BitVector &set, const Value *value) const {
    int index = numberOf(value);
    if (index >= 0) {
      set.set(index);
    }
  }

  void findLiveSets() {
    for (bool isChanged = true; isChanged;) {
      isChanged = false;
      for (Block &block : reverse(blocks)) {
        BitVector out = block.usedByNextPhis;
        for (BasicBlock *successor : successors(block.block)) {
          const Block &next = blocks[blockNumbers[successor]];
          BitVector needed = next.liveIn;
          needed.reset(next.definedByPhis);
          out |= needed;
        }
        BitVector in = out;
        in.reset(block.defined);
        in |= block.used;
        in |= block.definedByPhis;
        if (out != block.liveOut || in != block.liveIn) {
          block.liveOut = out;
          block.liveIn = in;
          isChanged = true;
        }
      }
    }
  }

  DenseMap<const Value *, unsigned> numbers;
  DenseMap<const BasicBlock *, unsigned> blockNumbers;
  std::vector<Block> blocks;
};

class Spiller {
public:
  Spiller(Function &function, const StringSet<> &safeFunctions)
      : function(function), safeFunctions(safeFunctions), liveness(function) {}

  void run() {
    findSpilled();
    if (spilled.empty()) {
      return;
    }
    findConflicts();
    chooseSlots();
    storeSpilled();
  }

  unsigned callCount = 0;  // with something live
  unsigned slotCount = 0;
  std::vector<unsigned> spilled;  // numbers of values

private:
  void findSpilled() {
    spilledIndexes.assign(liveness.values.size(), -1);
    for (unsigned block = 0; block < liveness.blockCount(); block++) {
      liveness.walkBackwards(block, [&](Instruction &instruction, const BitVector &live) {
        if (!canCollect(instruction, safeFunctions) || live.none()) {
          return;
        }
        callCount++;
        for (unsigned value : live.set_bits()) {
          if (spilledIndexes[value] < 0) {
            spilledIndexes[value] = spilled.size();
            spilled.push_back(value);
          }
        }
      });
    }
  }

  void addConflicts(const Value *value, const BitVector &live) {
    int number = liveness.numberOf(value);
    int own = number < 0 ? -1 : spilledIndexes[number];
    if (own < 0) {
      return;
    }
    for (unsigned other : live.set_bits()) {
      int index = spilledIndexes[other];
      if (index >= 0 && index != own) {
        conflicts[own].set(index);
        conflicts[index].set(own);
      }
    }
  }

  void findConflicts() {
    conflicts.assign(spilled.size(), BitVector(spilled.size()));
    for (unsigned index = 0; index < liveness.blockCount(); index++) {
      BitVector top = liveness.walkBackwards(
          index, [&](Instruction &instruction, const BitVector &live) { addConflicts(&instruction, live); });
      // phis (and, in the first block, the arguments) are all defined at the top of the block: each conflicts
      // with everything live there and with the others
      std::vector<const Value *> definedAtTop;
      for (const PHINode &phi : liveness.blockAt(index)->phis()) {
        definedAtTop.push_back(&phi);
      }
      if (index == 0) {
        for (const Argument &argument : function.args()) {
          definedAtTop.push_back(&argument);
        }
      }
      for (const Value *value : definedAtTop) {
        if (int number = liveness.numberOf(value); number >= 0) {
          top.set(number);
        }
      }
      for (const Value *value : definedAtTop) {
        addConflicts(value, top);
      }
    }
  }

  void chooseSlots() {
    slots.assign(spilled.size(), -1);
    for (unsigned i = 0; i < spilled.size(); i++) {
      BitVector taken(slotCount + 1);
      for (unsigned other : conflicts[i].set_bits()) {
        if (slots[other] >= 0) {
          taken.set(slots[other]);
        }
      }
      slots[i] = taken.find_first_unset();
      slotCount = std::max(slotCount, unsigned(slots[i]) + 1);
    }
  }

  static Instruction *afterDefinition(Value *value, Instruction *afterArguments) {
    if (isa<Argument>(value)) {
      return afterArguments;
    }
    if (auto *phi = dyn_cast<PHINode>(value)) {
      return &*phi->getParent()->getFirstInsertionPt();
    }
    return cast<Instruction>(value)->getNextNode();
  }

  void storeSpilled() {
    IRBuilder<> builder(&*function.getEntryBlock().getFirstInsertionPt());
    ArrayType *areaType = ArrayType::get(builder.getInt32Ty(), slotCount);
    AllocaInst *area = builder.CreateAlloca(areaType, nullptr, "gcspill");
    // stale words of earlier frames would keep dead objects alive
    Instruction *clearing = builder.CreateMemSet(area, builder.getInt8(0), slotCount * 4, MaybeAlign(4),
                                                 /*isVolatile=*/true);
    for (unsigned i = 0; i < spilled.size(); i++) {
      Value *value = liveness.values[spilled[i]];
      builder.SetInsertPoint(afterDefinition(value, clearing->getNextNode()));
      Value *slot = builder.CreateConstInBoundsGEP2_32(areaType, area, 0, slots[i]);
      builder.CreateStore(value, slot, /*isVolatile=*/true);
    }
  }

  Function &function;
  const StringSet<> &safeFunctions;
  Liveness liveness;
  std::vector<int> spilledIndexes;  // of each value, in `spilled`; -1: isn't
  std::vector<BitVector> conflicts;  // of each spilled value: those that need another slot
  std::vector<int> slots;
};

struct GcSpill : PassInfoMixin<GcSpill> {
  PreservedAnalyses run(Module &module, ModuleAnalysisManager &) {
    const StringSet<> safeFunctions = readNames("GCSPILL_SAFE"), skippedFunctions = readNames("GCSPILL_SKIP");
    unsigned functionCount = 0, callCount = 0, storeCount = 0, mostSlots = 0;
    for (Function &function : module) {
      bool hasCalls = any_of(function, [&](const BasicBlock &block) {
        return any_of(block,
                      [&](const Instruction &instruction) { return canCollect(instruction, safeFunctions); });
      });
      if (!hasCalls || skippedFunctions.contains(function.getName())) {
        continue;
      }
      Spiller spiller(function, safeFunctions);
      spiller.run();
      functionCount += !spiller.spilled.empty();
      callCount += spiller.callCount;
      storeCount += spiller.spilled.size();
      mostSlots = std::max(mostSlots, spiller.slotCount);
    }
    errs() << "gc-spill: functions=" << functionCount << " calls=" << callCount << " stores=" << storeCount
           << " max-slots=" << mostSlots << "\n";
    return PreservedAnalyses::none();
  }
};

}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "GcSpill", "0.1", [](PassBuilder &builder) {
            builder.registerPipelineParsingCallback(
                [](StringRef name, ModulePassManager &manager, ArrayRef<PassBuilder::PipelineElement>) {
                  if (name != "gc-spill") {
                    return false;
                  }
                  manager.addPass(GcSpill());
                  return true;
                });
          }};
}
