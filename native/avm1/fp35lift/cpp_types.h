// C++ types by their names: their sizes in the two builds, and those in a mangled name.
#pragma once

#include "support.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/Demangle/Demangle.h"
#include <vector>

// The size of a C scalar that is the same in both builds, or 0.
inline unsigned scalar(StringRef T) {
  return StringSwitch<unsigned>(T)
      .Cases("bool", "char", "signed char", "unsigned char", 1)
      .Cases("short", "unsigned short", "char16_t", 2)
      .Cases("int", "unsigned int", "float", "wchar_t", 4)
      .Cases("long long", "unsigned long long", "double", 8)
      .Default(0);
}

// An FP35 type of 8 bytes that takes 4 here: a pointer or a long.
inline bool word(StringRef T) {
  return T.ends_with("*") || T == "long" || T == "unsigned long";
}

// What a mangled name says of a function: its class, and its parameter types with `&` and const dropped.
struct Mangled {
  bool Known = false, Variadic = false;
  std::string Class;
  std::vector<std::string> Params;
};

inline Mangled mangled(StringRef Name) {
  Mangled M;
  ItaniumPartialDemangler D;
  std::string Kept = Name.str();  // the demangler points into it
  if (D.partialDemangle(Kept.c_str()) || !D.isFunction()) {
    return M;
  }
  M.Known = true;
  auto Text = [](char *S) {
    std::string R = S ? S : "";
    free(S);
    return R;
  };
  M.Class = Text(D.getFunctionDeclContextName(nullptr, nullptr));
  std::string List = Text(D.getFunctionParameters(nullptr, nullptr));
  StringRef L = StringRef(List).drop_front().drop_back();
  for (size_t Depth = 0, Start = 0, I = 0; I <= L.size(); ++I) {
    if (I < L.size() && (L[I] == '<' || L[I] == '(')) {
      ++Depth;
    }
    if (I < L.size() && (L[I] == '>' || L[I] == ')')) {
      --Depth;
    }
    if (I != L.size() && (L[I] != ',' || Depth)) {
      continue;
    }
    std::string T = L.slice(Start, I).trim().str();
    Start = I + 1;
    for (StringRef Qualifier : {" const", "const "}) {
      for (size_t At; (At = T.find(Qualifier)) != std::string::npos;) {
        T.erase(At, Qualifier.size());
      }
    }
    if (T == "...") {
      M.Variadic = true;
    } else if (StringRef(T).contains('(')) {
      M.Params.push_back("void*");
    } else if (!T.empty()) {
      M.Params.push_back(T.back() == '&' ? T.substr(0, T.size() - 1) + "*" : T);
    }
  }
  return M;
}
