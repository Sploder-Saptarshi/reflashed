// What every part of fp35lift uses: errors and names.
#pragma once

#include "llvm/ADT/StringExtras.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/FormatVariadic.h"
#include "llvm/Support/raw_ostream.h"
#include <map>
#include <string>

using namespace llvm;

// The opcode that --control lifts wrongly
inline std::string Control;
inline unsigned Errors;

[[noreturn]] inline void die(const Twine &Msg) {
  errs() << "fp35lift: " << Msg << "\n";
  exit(1);
}

template <class T> T check(Expected<T> E, const Twine &What) {
  if (!E) {
    die(What + ": " + toString(E.takeError()));
  }
  return std::move(*E);
}

inline std::string hex(uint64_t V) {
  return "0x" + utohexstr(V, /*LowerCase=*/true);
}

// The key of a field row: four hex digits, so that a table sorted by key is sorted by offset.
inline std::string fieldKey(StringRef Type, int64_t Off) {
  return (Type + "+" + formatv("{0:x4}", Off)).str();
}

template <class Map, class Pred> void dropIf(Map &M, Pred P) {
  for (auto It = M.begin(); It != M.end();) {
    It = P(*It) ? M.erase(It) : std::next(It);
  }
}

// Whether Text matches Pattern, in which one `*` stands for any text; Star receives that text.
inline bool glob(StringRef Pattern, StringRef Text, std::string &Star) {
  if (!Pattern.contains('*')) {
    return Pattern == Text;
  }
  auto [Head, Tail] = Pattern.split('*');
  if (Text.size() < Head.size() + Tail.size() || !Text.starts_with(Head) || !Text.ends_with(Tail)) {
    return false;
  }
  Star = Text.slice(Head.size(), Text.size() - Tail.size()).str();
  return true;
}
