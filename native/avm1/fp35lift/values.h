#pragma once

#include "support.h"
#include <array>
#include <map>

// What the lifter knows of the 64-bit value in a register or 8-byte frame slot. The order is that of the
// first four kinds: each knows less than the next.
struct Val {
  enum Kind : uint8_t {
    Dead,  // nothing: undefined at entry, or left by a call
    Low,  // its low 32 bits are defined: a 32-bit argument or result
    Word,  // a 32-bit value, zero-extended
    Any,  // a 64-bit value
    Imm,  // the integer Off
    Page,  // the page Off that adrp names; it has no run-time value
    // the function or variable Type by name alone: an import read from the GOT, or a function that a
    // row turns into nothing; it has no run-time value
    Import,
    Data,  // the FP35 address Off, inside read-only bytes that the module copies
    Frame,  // the address Off bytes from the sp at entry
    Obj,  // a pointer to the FP35 type Type
    VTable,  // the vtable pointer of an object of the FP35 type Type
    Func,  // the address of the FP35 function Type, read from a vtable
  } K = Dead;

  int64_t Off = 0;
  std::string Type;

  bool operator==(const Val &O) const { return K == O.K && Off == O.Off && Type == O.Type; }

  bool wide() const { return K != Dead && K != Low && K != Word; }
};

inline Val obj(StringRef T) {
  return T == "void" ? Val{Val::Any} : Val{Val::Obj, 0, T.str()};
}

struct State {
  std::array<Val, 32> X;
  uint32_t Fp = 0;  // the floating-point registers that hold a value
  bool Flags = false;  // NZCV hold a comparison
  std::map<int64_t, Val> Slots;  // 8-byte frame slots whose content is more than a number

  bool operator==(const State &O) const {
    return X == O.X && Fp == O.Fp && Flags == O.Flags && Slots == O.Slots;
  }

  void join(const State &O) {
    for (unsigned I = 0; I < X.size(); ++I) {
      if (!(X[I] == O.X[I])) {
        bool Valueless = X[I].K == Val::Page || X[I].K == Val::Import || O.X[I].K == Val::Page ||
                         O.X[I].K == Val::Import;
        Val::Kind Least = std::min(X[I].K, O.X[I].K);
        X[I] = {Valueless ? Val::Dead : Least <= Val::Low ? Least : Val::Any};
      }
    }
    Fp &= O.Fp;
    Flags &= O.Flags;
    dropIf(Slots, [&](auto &E) { return !O.Slots.count(E.first) || !(O.Slots.at(E.first) == E.second); });
  }
};
