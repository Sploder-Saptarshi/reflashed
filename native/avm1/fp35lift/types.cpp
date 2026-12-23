// What the tables say of FP35's types.
#include "lift.h"

std::optional<Field> Lift::field(StringRef Type, int64_t Off) const {
  Table::Match R = T.find("field", fieldKey(Type, Off));
  if (!R) {
    return std::nullopt;
  }
  Field F = Fields.at(*R.Key);
  F.Value = R.value();
  return F;
}

const Lift::Element *Lift::element(StringRef Type) const {
  Table::Match R = T.find("sizeof", Type);
  return R ? &Elements.at(*R.Key) : nullptr;
}

// The FP35 size of a type, or 0 where no row gives it.
uint64_t Lift::size(StringRef Type) const {
  if (unsigned Size = scalar(Type)) {
    return Size;
  }
  if (word(Type)) {
    return 8;
  }
  const Element *E = element(Type);
  return E ? E->Size : 0;
}

// What an object of the FP35 type C starts with: {its base class or first member object, ""}, or {"", T}
// where it starts with a pointer to T.
std::pair<std::string, std::string> Lift::starts(StringRef C) const {
  std::optional<Field> F = C.empty() || scalar(C) || word(C) ? std::nullopt : field(C, 0);
  StringRef V = F ? StringRef(F->Value) : "";
  if (V.consume_front("obj:") || V.consume_front("base:")) {
    return {V.str(), ""};
  }
  return {"", V.consume_front("ptr:") ? V.str() : ""};
}

// The type T where an object of the FP35 type C holds a T* first, itself or in what it starts with.
std::string Lift::wraps(StringRef C) const {
  auto [Object, Pointee] = starts(C);
  return Object.empty() ? Pointee : wraps(Object);
}

// Whether a pointer to the FP35 type Have may be passed where one to Want is expected: the same type,
// untyped bytes, a base class, a type that holds first what Have is, or for a void** anything that holds a
// pointer first. The address of a plain scalar member has no class to compare.
bool Lift::fits(StringRef Have, StringRef Want) const {
  if (Have == Want || Want == "void" || scalar(Want) == 1 || scalar(Have) || Have == "long") {
    return true;
  }
  if (Want == "void*") {
    return Have.ends_with("*") || !wraps(Have).empty();
  }
  std::string Base = starts(Have).first;
  return (!Base.empty() && fits(Base, Want)) || (Have.ends_with("*") && wraps(Want) == Have.drop_back());
}

// What a register holds that carries an object of the FP35 type C by value.
Val Lift::held(StringRef C) const {
  std::string Pointee = wraps(C);
  return Pointee.empty() ? Val{Val::Any} : obj(Pointee);
}
