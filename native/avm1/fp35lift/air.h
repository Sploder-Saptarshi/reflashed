// The other side: AIR as armv7 bitcode.
#pragma once

#include "support.h"
#include "cpp_types.h"
#include "llvm/Bitcode/BitcodeReader.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"
#include "llvm/Linker/IRMover.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"

// What a field row resolves to.
struct Field {
  StructType *Struct = nullptr;
  SmallVector<unsigned, 4> Path;
  Type *Leaf = nullptr;
  std::string Value;
};

// The armv7 members, lazily loaded into one context: function types by name, witnesses, and vtables.
class Air {
  std::vector<std::unique_ptr<MemoryBuffer>> Buffers;
  StringMap<Module *> Members;
  StringMap<MemoryBufferRef> Bitcode;  // by module identifier

public:
  std::vector<std::unique_ptr<Module>> Modules;
  StringMap<Function *> Defined;

  Air(LLVMContext &Ctx, StringRef Dir) {
    std::error_code EC;
    std::vector<std::string> Paths;
    for (sys::fs::directory_iterator It(Dir, EC), End; It != End && !EC; It.increment(EC)) {
      if (StringRef(It->path()).ends_with(".bc")) {
        Paths.push_back(It->path());
      }
    }
    // In name order, not the order the file system lists them in: Defined keeps the first member's copy of an
    // inline function, and the first member gives the lifted module its target triple.
    sort(Paths);
    for (StringRef Path : Paths) {
      auto Buf = MemoryBuffer::getFile(Path);
      if (!Buf) {
        die(Path + ": " + Buf.getError().message());
      }
      Buffers.push_back(std::move(*Buf));
      Bitcode[Path] = Buffers.back()->getMemBufferRef();
      Modules.push_back(check(getLazyBitcodeModule(Buffers.back()->getMemBufferRef(), Ctx), Path));
      Members[sys::path::stem(Path)] = Modules.back().get();
      for (Function &F : *Modules.back()) {
        if (!F.isDeclarationForLinker() && !F.hasLocalLinkage()) {
          Defined.try_emplace(F.getName(), &F);
        }
      }
    }
    if (EC || Modules.empty()) {
      die(Dir + ": no members");
    }
  }

  // The first instruction of member:function that matches.
  const Instruction *find(StringRef Witness, function_ref<bool(const Instruction &)> Match) {
    auto [Member, Name] = Witness.split(':');
    Module *M = Members.lookup(Member);
    Function *F = M ? M->getFunction(Name) : nullptr;
    if (!F || F->isDeclaration()) {
      die("no AIR function " + Witness);
    }
    if (Error E = F->materialize()) {
      die(Witness + ": " + toString(std::move(E)));
    }
    for (Instruction &I : instructions(*F)) {
      if (Match(I)) {
        return &I;
      }
    }
    return nullptr;
  }

  // Gives M a copy of each inline (linkonce) AIR function it calls, with what that needs from its member.
  // Every member that calls one has its own copy, which compiling the member drops once it is inlined
  // everywhere.
  void copyInline(Module &M) {
    std::map<std::string, std::vector<std::string>> ByMember;
    for (Function &F : M) {
      if (Function *Air = F.isDeclaration() ? Defined.lookup(F.getName()) : nullptr;
          Air && Air->hasLinkOnceLinkage()) {
        ByMember[Air->getParent()->getModuleIdentifier()].push_back(F.getName().str());
      }
    }
    for (auto &[Path, Names] : ByMember) {
      std::unique_ptr<Module> Member = check(getLazyBitcodeModule(Bitcode.lookup(Path), M.getContext()),
                                             Path);
      std::vector<GlobalValue *> Copies;
      for (const std::string &Name : Names) {
        if (M.getFunction(Name)->isDeclaration()) {
          Copies.push_back(Member->getFunction(Name));
        }
      }
      // What the copies use that is local or inline in the member comes along; the rest stays declared.
      auto Inline = [](GlobalValue &GV, IRMover::ValueAdder Add) {
        if (GV.hasLinkOnceLinkage()) {
          Add(GV);
        }
      };
      if (Error E = IRMover(M).move(std::move(Member), Copies, Inline, false)) {
        die(Path + ": " + toString(std::move(E)));
      }
    }
  }

  // The slot of a virtual function in member:vtable, counted from the Itanium address point.
  std::optional<unsigned> slot(StringRef VTable, StringRef Function) {
    auto [Member, Name] = VTable.split(':');
    Module *M = Members.lookup(Member);
    GlobalVariable *G = M ? M->getGlobalVariable(Name, /*AllowInternal=*/true) : nullptr;
    if (!G || G->isDeclaration()) {
      die("no AIR vtable " + VTable);
    }
    if (Error E = G->materialize()) {
      die(VTable + ": " + toString(std::move(E)));
    }
    auto *Tables = dyn_cast<ConstantStruct>(G->getInitializer());
    const unsigned AddressPoint = 2;
    for (unsigned I = AddressPoint; Tables && I < Tables->getOperand(0)->getNumOperands(); ++I) {
      if (Tables->getOperand(0)->getOperand(I)->getName() == Function) {
        return I - AddressPoint;
      }
    }
    return std::nullopt;
  }
};

// Struct names repeat within a member and across members; each copy has one more numeric suffix.
inline bool sameName(StructType *T, StringRef Name) {
  if (!T->hasName()) {
    return false;
  }
  StringRef N = T->getName();
  return N.consume_front(Name) &&
         (N.empty() || (N.starts_with(".") && N.find_first_not_of(".0123456789") == StringRef::npos));
}
