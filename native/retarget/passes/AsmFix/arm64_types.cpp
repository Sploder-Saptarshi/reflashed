#include "arm64_types.h"
#include "llvm/ADT/SmallVectorExtras.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/Support/raw_ostream.h"
using namespace llvm;

/** A type's name without the numbers that a module gives to templates' and anonymous types: "a.b.12.3" ->
 * "a.b" */
static StringRef withoutNumbers(StringRef name) {
  for (;;) {
    auto [rest, number] = name.rsplit('.');
    if (number.empty() || !all_of(number, isDigit)) {
      return name;
    }
    name = rest;
  }
}

static bool isPadding(Type *type) {
  auto *array = dyn_cast<ArrayType>(type);
  return (array ? array->getElementType() : type)->isIntegerTy(8);
}

void Arm64Types::match(ArrayRef<StructType *> structs, ArrayRef<std::string> theirNames) {
  for (auto [type, name] : zip(structs, theirNames)) {
    names[type] = name;
  }
  for (auto [type, name] : zip(structs, theirNames)) {
    if (StringRef(name).contains(".anon")) {
      continue;
    }
    StructType *ours = StructType::getTypeByName(armv7.getContext(), name);
    if (ours && ours != type) {
      pair(type, ours, name);
    }
  }
}

Type *Arm64Types::remapType(Type *type) {
  if (auto found = mapped.find(type); found != mapped.end()) {
    return found->second;
  }
  auto remapAll = [&](ArrayRef<Type *> types) {
    return map_to_vector(types, [&](Type *each) { return remapType(each); });
  };
  Type *result = type;
  if (auto *record = dyn_cast<StructType>(type)) {
    if (record->isLiteral()) {
      result = StructType::get(type->getContext(), remapAll(record->elements()), record->isPacked());
    }
  } else if (auto *array = dyn_cast<ArrayType>(type)) {
    result = ArrayType::get(remapType(array->getElementType()), array->getNumElements());
  } else if (auto *vector = dyn_cast<VectorType>(type)) {
    result = VectorType::get(remapType(vector->getElementType()), vector->getElementCount());
  } else if (auto *function = dyn_cast<FunctionType>(type)) {
    result = FunctionType::get(remapType(function->getReturnType()), remapAll(function->params()),
                               function->isVarArg());
  }
  return mapped[type] = result;
}

bool Arm64Types::isUnmatched(Type *type, int depth) const {
  if (depth > 8) {
    return false;
  }
  if (auto *array = dyn_cast<ArrayType>(type)) {
    return isUnmatched(array->getElementType(), depth + 1);
  }
  auto *record = dyn_cast<StructType>(type);
  if (!record) {
    return false;
  }
  auto named = names.find(record);
  if (named != names.end() && !mapped.count(record)) {
    // one that only the arm64 build has is fine
    StringRef name = named->second;
    if (name.contains(".anon") || StructType::getTypeByName(armv7.getContext(), name)) {
      return true;
    }
  }
  return any_of(record->elements(), [&](Type *field) { return isUnmatched(field, depth + 1); });
}

int Arm64Types::fieldIndex(StructType *arm64, unsigned field) const {
  auto found = fields.find(arm64);
  return found == fields.end() ? int(field) : found->second[field];
}

/** Whether a field of the one type can be the same field as one of the other */
bool Arm64Types::compatible(Type *arm64, Type *armv7) const {
  if (arm64 == armv7) {
    return true;
  }
  if (arm64->isIntegerTy(64) && armv7->isIntegerTy(32)) {
    return true;  // long, size_t
  }
  if (auto *a = dyn_cast<StructType>(arm64)) {
    auto *b = dyn_cast<StructType>(armv7);
    if (!b) {
      return false;
    }
    if (a->isLiteral() || b->isLiteral()) {
      return a->getNumElements() == b->getNumElements();
    }
    auto named = names.find(a);
    StringRef name = named == names.end() ? a->getName() : StringRef(named->second);
    return withoutNumbers(name) == withoutNumbers(b->getName());
  }
  if (auto *a = dyn_cast<ArrayType>(arm64)) {
    auto *b = dyn_cast<ArrayType>(armv7);
    return b && a->getNumElements() == b->getNumElements() &&
           compatible(a->getElementType(), b->getElementType());
  }
  if (auto *a = dyn_cast<VectorType>(arm64)) {
    auto *b = dyn_cast<VectorType>(armv7);
    return b && a->getElementCount() == b->getElementCount() &&
           compatible(a->getElementType(), b->getElementType());
  }
  return false;
}

/** Matches two types, and those of their fields. `name`: the struct that this began with */
void Arm64Types::pair(Type *arm64, Type *armv7, const std::string &name) {
  if (auto *a = dyn_cast<ArrayType>(arm64)) {
    if (auto *b = dyn_cast<ArrayType>(armv7)) {
      pair(a->getElementType(), b->getElementType(), name);
    }
    return;
  }
  auto *a = dyn_cast<StructType>(arm64), *b = dyn_cast<StructType>(armv7);
  if (!a || !b || a == b || a->isLiteral() || b->isLiteral() || !paired.insert(a).second || a->isOpaque() ||
      b->isOpaque()) {
    return;
  }

  std::vector<int> indices;
  unsigned ours = 0, count = a->getNumElements(), ourCount = b->getNumElements();
  while (indices.size() < count) {
    Type *field = a->getElementType(indices.size());
    if (ours < ourCount && compatible(field, b->getElementType(ours))) {
      indices.push_back(ours++);
    } else if (isPadding(field)) {
      indices.push_back(-1);
    } else if (ours < ourCount && isPadding(b->getElementType(ours))) {
      ours++;
    } else {
      break;
    }
  }
  while (ours < ourCount && isPadding(b->getElementType(ours))) {
    ours++;
  }
  if (indices.size() < count || ours < ourCount) {
    errs() << "a64-graft: fields don't line up in " << name << " (" << a->getName() << ")\n";
    return;
  }

  mapped[a] = b;
  bool same = count == ourCount &&
              all_of(enumerate(indices), [](auto each) { return each.value() == int(each.index()); });
  if (!same) {
    fields[a] = indices;
  }
  for (auto [field, index] : zip(a->elements(), indices)) {
    if (index >= 0) {
      pair(field, b->getElementType(index), name);
    }
  }
}
