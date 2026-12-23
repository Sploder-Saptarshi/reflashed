// What the files of AsmFix share.
#pragma once
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Module.h"
#include <string>

/** The text of a piece of inline assembly, without tabs and spaces */
std::string assemblyOf(const llvm::CallInst *call);

/** Replaces a call of inline assembly with plain IR. False: there is no port of it. */
bool replaceSnippet(llvm::CallInst *call);

/** Whether lowerNeon() handles this call of an llvm.arm.* intrinsic */
bool canLowerNeon(llvm::CallInst *call);

/** Builds plain IR for a call of llvm.arm.neon.*, and gives its result; nullptr if there is none for it */
llvm::Value *lowerNeon(llvm::CallInst *call);
