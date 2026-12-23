// Which of armv7's types the types of the same module's arm64 build are.
#pragma once
#include "llvm/IR/Module.h"
#include "llvm/Transforms/Utils/ValueMapper.h"
#include <map>
#include <set>
#include <string>
#include <vector>

/**
 * Structs are matched by name, and field by field: clang puts explicit padding into packed LP64 structs.
 * Anonymous ones (struct.anon.N, numbered in each module) are found through the named struct that holds them.
 */
class Arm64Types : public llvm::ValueMapTypeRemapper {
public:
  explicit Arm64Types(llvm::Module &armv7) : armv7(armv7) {}

  /** `structs`: the arm64 module's; `names`: what they are called there */
  void match(llvm::ArrayRef<llvm::StructType *> structs, llvm::ArrayRef<std::string> names);

  llvm::Type *remapType(llvm::Type *type) override;

  /**
   * Whether the type has an arm64 struct in it that should have one of armv7's, but was not matched. Not
   * those that remapType() has kept as they are: only small ones of 16-bit fields occur, the same in both
   * builds.
   */
  bool isUnmatched(llvm::Type *type, int depth = 0) const;

  /** Whether the struct's fields have other numbers in armv7 */
  bool isReshaped(llvm::StructType *arm64) const { return fields.count(arm64); }

  /** The number that a field of an arm64 struct has in armv7; -1 for padding */
  int fieldIndex(llvm::StructType *arm64, unsigned field) const;

private:
  void pair(llvm::Type *arm64, llvm::Type *armv7, const std::string &name);
  bool compatible(llvm::Type *arm64, llvm::Type *armv7) const;

  llvm::Module &armv7;
  std::map<llvm::Type *, llvm::Type *> mapped;
  std::map<llvm::StructType *, std::string> names;  // of all structs of the arm64 module
  std::set<llvm::StructType *> paired;
  std::map<llvm::StructType *, std::vector<int>> fields;
};
