// Function bodies from AIR's arm64 build, where Adobe compiled plain C++ instead of ARM assembly.
#pragma once
#include "arm64_types.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include <memory>

/**
 * Gives functions of an armv7 module the bodies that they have in the same module's arm64 build. That is
 * LP64, so long and size_t fields are read and written at armv7's width, and calls cast to the armv7
 * function's signature. What this cannot vouch for (byte offsets, 64-bit loads that are not of a struct's
 * field) goes to stderr, to be looked at.
 */
class Arm64Bodies {
public:
  /** `file`: the arm64 module. Without it nothing is replaced. */
  Arm64Bodies(llvm::Module &armv7, const std::string &file);

  /** False: the function stays as it was, or has no body any more if the one it got turned out to be of no
   * use. */
  bool replace(llvm::Function &function);

private:
  bool isUsable(llvm::Function &body) const;
  void copyBody(llvm::Function &from, llvm::Function &to);

  llvm::GlobalValue *mapGlobal(llvm::GlobalValue *global);
  llvm::Function *declare(llvm::Function &theirs);
  void mapGlobalsIn(llvm::Value *value);

  void renumberFields(llvm::GetElementPtrInst *access, llvm::Type *arm64Type);
  void makeArmv7(llvm::Function &function);
  void narrowLoad(llvm::LoadInst *load);
  void narrowStore(llvm::StoreInst *store);
  bool loadSecret(llvm::LoadInst *load);
  void matchCall(llvm::CallInst *call);
  void matchIndirectCall(llvm::CallInst *call);

  bool isEightByteRecord(llvm::Type *type) const;

  llvm::Module &armv7;
  std::unique_ptr<llvm::Module> arm64;  // in armv7's context
  Arm64Types types;
  llvm::ValueToValueMapTy mapped;
};
