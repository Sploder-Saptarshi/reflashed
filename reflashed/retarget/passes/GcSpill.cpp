// Pass plugin "gc-spill": make every 32-bit value (pointer or integer, so Atoms too) that is live across a
// call visible to MMgc's conservative stack scan.
//
// In wasm, values a function keeps in locals are not in linear memory, so a collection triggered inside a
// call cannot see them and may free objects the caller still uses (found with greedy GC: AvmCore's own
// constructor crashed). Before each call we store (volatile) every such live value into a spill area in the
// function's linear-memory frame; slots are shared between values never live at the same call.
//
//   opt -load-pass-plugin=./GcSpill.so -passes=gc-spill in.ll -o out.ll     (wasm32 IR, before llc)
#include "llvm/IR/PassManager.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/CFG.h"
#include "llvm/ADT/BitVector.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Support/raw_ostream.h"
#include <vector>
#include <fstream>
#include <string>
#include <set>
using namespace llvm;
// GCSPILL_SAFE=<file>: functions that can never collect (reflashed/retarget/gc_graph.py); calls to them need
// no spills. GCSPILL_SKIP=<file>: functions left alone altogether (reflashed/retarget/no-spill.txt).
static std::set<std::string> *gSafe, *gSkip;

static void loadSafe() {
  if (gSafe) {
    return;
  }
  gSafe = new std::set<std::string>();
  gSkip = new std::set<std::string>();
  if (const char *p = getenv("GCSPILL_SKIP")) {
    std::ifstream f(p);
    std::string l;
    while (std::getline(f, l)) {
      if (!l.empty()) {
        gSkip->insert(l);
      }
    }
  }
  if (const char *p = getenv("GCSPILL_SAFE")) {
    std::ifstream f(p);
    std::string l;
    while (std::getline(f, l)) {
      if (!l.empty()) {
        gSafe->insert(l);
      }
    }
  }
}

namespace {
static bool isCand(Value *V) {
  if (isa<AllocaInst>(V)) {
    return false;
  }
  if (!isa<Instruction>(V) && !isa<Argument>(V)) {
    return false;
  }
  Type *T = V->getType();
  return T->isPointerTy() || T->isIntegerTy(32);
}

static bool isSpillCall(Instruction &I) {
  auto *CB = dyn_cast<CallBase>(&I);
  if (!CB || CB->isInlineAsm()) {
    return false;
  }
  if (isa<IntrinsicInst>(CB)) {
    return false;
  }
  if (Function *F = CB->getCalledFunction()) {
    StringRef N = F->getName();
    if (N.starts_with("llvm.") || N == "memcpy" || N == "memset" || N == "memmove" || N == "setjmp" ||
        N == "saveSetjmp" || N == "testSetjmp" || N == "getTempRet0" || N == "setTempRet0" ||
        N == "__wasm_longjmp" || N == "longjmp" || N.starts_with("m_") || N == "strlen" || N == "memcmp") {
      return false;
    }
    if (gSafe->count(N.str())) {
      return false;
    }
  }
  return true;
}

struct GcSpill : PassInfoMixin<GcSpill> {
  unsigned nFuncs = 0, nCalls = 0, nStores = 0, maxSlots = 0;

  void runOn(Function &F) {
    if (gSkip->count(F.getName().str())) {
      return;
    }
    std::vector<CallBase *> calls;
    for (BasicBlock &B : F) {
      for (Instruction &I : B) {
        if (isSpillCall(I)) {
          calls.push_back(cast<CallBase>(&I));
        }
      }
    }
    if (calls.empty()) {
      return;
    }
    // number candidate values
    DenseMap<Value *, unsigned> num;
    std::vector<Value *> vals;
    for (Argument &A : F.args()) {
      if (isCand(&A)) {
        num[&A] = vals.size();
        vals.push_back(&A);
      }
    }
    for (BasicBlock &B : F) {
      for (Instruction &I : B) {
        if (isCand(&I)) {
          num[&I] = vals.size();
          vals.push_back(&I);
        }
      }
    }
    unsigned N = vals.size();
    if (!N) {
      return;
    }
    // block indices
    DenseMap<BasicBlock *, unsigned> bi;
    std::vector<BasicBlock *> blocks;
    for (BasicBlock &B : F) {
      bi[&B] = blocks.size();
      blocks.push_back(&B);
    }
    unsigned NB = blocks.size();
    std::vector<BitVector> use(NB, BitVector(N)), def(NB, BitVector(N)), phiDef(NB, BitVector(N)),
        liveIn(NB, BitVector(N)), liveOut(NB, BitVector(N));
    // phiUse[b] : values used by phis in successors along edge from b
    std::vector<BitVector> phiUse(NB, BitVector(N));
    for (unsigned b = 0; b < NB; b++) {
      BasicBlock *B = blocks[b];
      if (b == 0) {
        for (Argument &A : F.args()) {
          if (isCand(&A)) {
            def[b].set(num[&A]);
          }
        }
      }
      for (Instruction &I : *B) {
        if (auto *P = dyn_cast<PHINode>(&I)) {
          for (unsigned k = 0; k < P->getNumIncomingValues(); k++) {
            Value *V = P->getIncomingValue(k);
            auto It = num.find(V);
            if (It != num.end()) {
              phiUse[bi[P->getIncomingBlock(k)]].set(It->second);
            }
          }
          if (isCand(P)) {
            phiDef[b].set(num[P]);
            def[b].set(num[P]);
          }
          continue;
        }
        for (Value *Op : I.operands()) {
          auto It = num.find(Op);
          if (It != num.end() && !def[b].test(It->second)) {
            use[b].set(It->second);
          }
        }
        if (isCand(&I)) {
          def[b].set(num[&I]);
        }
      }
    }
    // backward dataflow
    bool changed = true;
    while (changed) {
      changed = false;
      for (int b = NB - 1; b >= 0; b--) {
        BitVector out = phiUse[b];
        for (BasicBlock *S : successors(blocks[b])) {
          BitVector t = liveIn[bi[S]];
          t.reset(phiDef[bi[S]]);
          out |= t;
        }
        BitVector in = out;
        in.reset(def[b]);
        in |= use[b];
        in |= phiDef[b];
        if (out != liveOut[b] || in != liveIn[b]) {
          liveOut[b] = out;
          liveIn[b] = in;
          changed = true;
        }
      }
    }
    // live sets at calls
    std::vector<std::pair<CallBase *, std::vector<unsigned>>> at;
    for (unsigned b = 0; b < NB; b++) {
      BitVector live = liveOut[b];
      BasicBlock *B = blocks[b];
      for (auto It = B->rbegin(); It != B->rend(); ++It) {
        Instruction &I = *It;
        if (isCand(&I)) {
          live.reset(num[&I]);
        }
        if (isa<PHINode>(&I)) {
          continue;
        }
        if (isSpillCall(I)) {
          std::vector<unsigned> s;
          for (int v = live.find_first(); v >= 0; v = live.find_next(v)) {
            s.push_back(v);
          }
          if (!s.empty()) {
            at.push_back({cast<CallBase>(&I), s});
          }
        }
        for (Value *Op : I.operands()) {
          auto J = num.find(Op);
          if (J != num.end()) {
            live.set(J->second);
          }
        }
      }
    }
    if (at.empty()) {
      return;
    }
    // Values live across at least one call are stored once, right after their definition, into a slot
    // they own for their whole live range (cheaper than storing before every call: in AIR's interpreter
    // loop most of them are set up once outside the loop). Slots are shared by non-interfering values.
    std::vector<int> sidx(N, -1);
    std::vector<unsigned> spilled;
    for (auto &P : at) {
      for (unsigned v : P.second) {
        if (sidx[v] < 0) {
          sidx[v] = spilled.size();
          spilled.push_back(v);
        }
      }
    }
    unsigned S = spilled.size();
    std::vector<BitVector> inter(S, BitVector(S));
    auto interfereWithLive = [&](unsigned v, const BitVector &live) {
      int a = sidx[v];
      if (a < 0) {
        return;
      }
      for (int w = live.find_first(); w >= 0; w = live.find_next(w)) {
        int b = sidx[w];
        if (b < 0 || b == a) {
          continue;
        }
        inter[a].set(b);
        inter[b].set(a);
      }
    };
    for (unsigned b = 0; b < NB; b++) {
      BitVector live = liveOut[b];
      BasicBlock *B = blocks[b];
      for (auto It = B->rbegin(); It != B->rend(); ++It) {
        Instruction &I = *It;
        if (isCand(&I)) {
          live.reset(num[&I]);
          interfereWithLive(num[&I], live);
        }
        if (isa<PHINode>(&I)) {
          continue;
        }
        for (Value *Op : I.operands()) {
          auto J = num.find(Op);
          if (J != num.end()) {
            live.set(J->second);
          }
        }
      }
      // phis (and, in the entry block, the arguments) are all defined at the block top: each interferes
      // with everything live there and with the others
      BitVector top = live;
      for (PHINode &P : B->phis()) {
        if (isCand(&P)) {
          top.set(num[&P]);
        }
      }
      if (b == 0) {
        for (Argument &A : F.args()) {
          if (isCand(&A)) {
            top.set(num[&A]);
          }
        }
      }
      for (PHINode &P : B->phis()) {
        if (isCand(&P)) {
          interfereWithLive(num[&P], top);
        }
      }
      if (b == 0) {
        for (Argument &A : F.args()) {
          if (isCand(&A)) {
            interfereWithLive(num[&A], top);
          }
        }
      }
    }
    std::vector<int> color(S, -1);
    unsigned nslots = 0;
    for (unsigned k = 0; k < S; k++) {
      BitVector used(nslots + 1);
      for (int w = inter[k].find_first(); w >= 0; w = inter[k].find_next(w)) {
        if (color[w] >= 0) {
          used.set(color[w]);
        }
      }
      int c = used.find_first_unset();
      color[k] = c;
      if ((unsigned)c + 1 > nslots) {
        nslots = c + 1;
      }
    }
    IRBuilder<> EB(&*F.getEntryBlock().getFirstInsertionPt());
    Type *I32 = EB.getInt32Ty();
    AllocaInst *Area = EB.CreateAlloca(ArrayType::get(I32, nslots), nullptr, "gcspill");
    // start clean: stale words from earlier frames would otherwise keep dead objects alive (and get traced)
    Instruction *Clear = EB.CreateMemSet(Area, EB.getInt8(0), nslots * 4, MaybeAlign(4), /*volatile*/ true);
    for (unsigned k = 0; k < S; k++) {
      Value *V = vals[spilled[k]];
      Instruction *Pos;
      if (auto *A = dyn_cast<Argument>(V)) {
        (void)A;
        Pos = Clear->getNextNode();
      } else if (auto *P = dyn_cast<PHINode>(V)) {
        Pos = &*P->getParent()->getFirstInsertionPt();
      } else {
        Pos = cast<Instruction>(V)->getNextNode();
      }
      IRBuilder<> B(Pos);
      B.CreateStore(V, B.CreateConstInBoundsGEP2_32(Area->getAllocatedType(), Area, 0, color[k]),
                    /*volatile*/ true);
      nStores++;
    }
    nCalls += at.size();
    nFuncs++;
    if (nslots > maxSlots) {
      maxSlots = nslots;
    }
  }

  PreservedAnalyses run(Module &M, ModuleAnalysisManager &) {
    loadSafe();
    for (Function &F : M) {
      if (!F.isDeclaration()) {
        runOn(F);
      }
    }
    errs() << "gc-spill: functions=" << nFuncs << " calls=" << nCalls << " stores=" << nStores
           << " max-slots=" << maxSlots << "\n";
    return PreservedAnalyses::none();
  }
};
}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "GcSpill", "0.1", [](PassBuilder &PB) {
            PB.registerPipelineParsingCallback(
                [](StringRef N, ModulePassManager &MPM, ArrayRef<PassBuilder::PipelineElement>) {
                  if (N == "gc-spill") {
                    MPM.addPass(GcSpill());
                    return true;
                  }
                  return false;
                });
          }};
}
