// The tables that say how FP35 and AIR correspond (usage.h describes their rows).
#pragma once

#include "support.h"
#include "llvm/Support/MemoryBuffer.h"
#include <map>

// One row of a table.
struct Row {
  std::string Armv7, Value, Witness, Where;
};

class Table {
  std::map<std::string, std::map<std::string, Row>> Rows;

public:
  struct Match {
    const std::string *Key = nullptr;
    const Row *R = nullptr;
    std::string Star;

    explicit operator bool() const { return R; }

    std::string value() const {
      std::string V = R->Value;
      if (size_t At = V.find('*'); At != std::string::npos) {
        V.replace(At, 1, Star);
      }
      return V;
    }
  };

  void load(StringRef Path) {
    auto Buf = MemoryBuffer::getFile(Path);
    if (!Buf) {
      die(Path + ": " + Buf.getError().message());
    }
    SmallVector<StringRef, 0> Lines;
    (*Buf)->getBuffer().split(Lines, '\n', -1, /*KeepEmpty=*/false);
    std::pair<std::string, std::string> Prev;
    for (StringRef Line : Lines) {
      if (Line.starts_with("#")) {
        continue;
      }
      SmallVector<StringRef, 6> F;
      Line.split(F, '\t');
      static const std::set<StringRef> Kinds = {"call",   "data", "field",  "lift",
                                                "result", "site", "sizeof", "vtable"};
      if (F.size() != 6 || !Kinds.count(F[0]) || F[1].empty()) {
        die(Path + ": bad row: " + Line);
      }
      std::pair Key(F[0].str(), F[1].str());
      if (Key <= Prev) {
        die(Path + ": row out of order: " + Line);
      }
      Prev = Key;
      if (!Rows[Key.first]
               .try_emplace(Key.second, Row{F[2].str(), F[3].str(), F[4].str(), (Path + ": " + F[1]).str()})
               .second) {
        die(Path + ": row repeats another table's: " + Line);
      }
    }
  }

  const std::map<std::string, Row> &kind(StringRef Kind) const {
    static const std::map<std::string, Row> None;
    auto It = Rows.find(Kind.str());
    return It == Rows.end() ? None : It->second;
  }

  // The row of a kind with this key, or else the one row whose key matches it.
  Match find(StringRef Kind, StringRef Key) const {
    auto &K = kind(Kind);
    if (auto It = K.find(Key.str()); It != K.end()) {
      return {&It->first, &It->second, ""};
    }
    Match M;
    for (auto &[Pattern, R] : K) {
      std::string Star;
      if (!StringRef(Pattern).contains('*') || !glob(Pattern, Key, Star)) {
        continue;
      }
      if (M) {
        die(Key + " matches two " + Kind + " rows: " + *M.Key + " and " + Pattern);
      }
      M = {&Pattern, &R, Star};
    }
    return M;
  }
};
