// How lifted code calls a function: its type on both sides, and what the name says of its parameters.
#include "lift.h"

// An LLVM function type from a row; `ptr sret` marks the parameter SRet, and a number after a parameter's
// type is the one value it takes, kept in Only.
static FunctionType *functionType(const Module &M, StringRef Text, StringRef Where, int &SRet,
                                  std::map<unsigned, int64_t> &Only) {
  std::string S = Text.str();
  if (size_t At = S.find("ptr sret"); At != std::string::npos) {
    SRet = std::count(S.begin(), S.begin() + At, ',');
    S.erase(At + 3, 5);
  }
  for (size_t End = S.find_first_of(",)"); End != std::string::npos; End = S.find_first_of(",)", End + 1)) {
    size_t Space = S.rfind(' ', End);
    int64_t Value;
    if (Space == std::string::npos || StringRef(S).slice(Space + 1, End).getAsInteger(10, Value)) {
      continue;
    }
    Only[std::count(S.begin(), S.begin() + End, ',')] = Value;
    S.erase(Space, End - Space);
    End = Space;
  }
  SMDiagnostic Err;
  auto *FT = dyn_cast_or_null<FunctionType>(parseType(S, Err, M));
  if (!FT) {
    die(Where + ": not an LLVM function type: " + Text);
  }
  return FT;
}

// Whether FP35 passes the C++ type C as the LLVM type T.
static bool passes(StringRef C, Type *T) {
  if (C.empty()) {
    return true;
  }
  if (C.ends_with("*")) {
    return T->isPointerTy();
  }
  if (C == "float" || C == "double") {
    return C == "float" ? T->isFloatTy() : T->isDoubleTy();
  }
  if (C == "bool") {
    return T->isIntegerTy(1);
  }
  if (unsigned Size = scalar(C)) {
    return T->isIntegerTy(8 * Size);
  }
  if (word(C)) {
    return T->isIntegerTy(64);
  }
  return T->isPointerTy() || T->isIntegerTy(32) || T == ArrayType::get(Type::getInt32Ty(T->getContext()), 1);
}

// Each of these fills in a part of Out. They return what is wrong, or "".

// The C++ types of the parameters, by the name.
static std::string nameParameters(Callee &Out, StringRef Name, const FunctionType *Armv7) {
  Mangled N = mangled(Name);
  unsigned Fixed = Armv7->getNumParams() - (Out.SRet >= 0);
  if (N.Known && Fixed == N.Params.size() + 1 && !N.Class.empty()) {
    N.Params.insert(N.Params.begin(), N.Class + "*");
  }
  if (N.Known && (Fixed != N.Params.size() || N.Variadic != Armv7->isVarArg())) {
    return (Name + " has " + Twine(N.Params.size()) + " parameters by its name and " + Twine(Fixed) +
            " by its type")
        .str();
  }
  Out.C = N.Known ? N.Params : std::vector<std::string>(Fixed);
  if (Out.SRet >= 0) {
    Out.C.insert(Out.C.begin() + Out.SRet, "");
  }
  return "";
}

// The type as FP35 has it, where no row gives one: a long has 64 bits.
static FunctionType *widened(const Callee &Out, FunctionType *Armv7) {
  std::vector<Type *> Params(Armv7->param_begin(), Armv7->param_end());
  for (unsigned I = 0; I < Params.size(); ++I) {
    if (Params[I]->isIntegerTy(32) && (Out.C[I] == "long" || Out.C[I] == "unsigned long")) {
      Params[I] = Type::getInt64Ty(Armv7->getContext());
    }
  }
  return FunctionType::get(Armv7->getReturnType(), Params, Armv7->isVarArg());
}

// The two types may differ only in an i64 that is an i32 here.
static bool agree(const FunctionType *Fp35, const FunctionType *Armv7) {
  auto Narrowed = [](Type *There, Type *Here) {
    return There == Here || (There->isIntegerTy(64) && Here->isIntegerTy(32));
  };
  if (Fp35->getNumParams() != Armv7->getNumParams() ||
      !Narrowed(Fp35->getReturnType(), Armv7->getReturnType())) {
    return false;
  }
  for (unsigned I = 0; I < Armv7->getNumParams(); ++I) {
    if (!Narrowed(Fp35->getParamType(I), Armv7->getParamType(I))) {
      return false;
    }
  }
  return true;
}

static std::string checkParameters(Callee &Out, StringRef Name) {
  for (unsigned I = 0; I < Out.C.size(); ++I) {
    if (!passes(Out.C[I], Out.Fp35->getParamType(I))) {
      return (Name + ": parameter " + Twine(I) + " is " + Out.C[I] +
              " by its name, which its type contradicts")
          .str();
    }
    // An object that registers cannot carry is passed by reference.
    if (Out.Fp35->getParamType(I)->isPointerTy() && !Out.C[I].empty() && Out.C[I].back() != '*') {
      Out.C[I] += '*';
    }
  }
  return "";
}

// Integers narrower than 32 bits cross the wasm ABI extended, as AIR declares them or as their C type says.
// Returns whether that is known for all of them.
static bool extendNarrow(const Callee &Out, const Function *Air) {
  auto Extend = [&](Type *Ty, StringRef C, auto AirHas, auto Add) {
    if (!Ty->isIntegerTy() || Ty->getIntegerBitWidth() >= 32) {
      return true;
    }
    if (Air ? AirHas(Attribute::SExt) : C == "char" || C == "signed char" || C == "short") {
      Add(Attribute::SExt);
    } else if (Air ? AirHas(Attribute::ZExt) : Ty->isIntegerTy(1) || C.starts_with("unsigned")) {
      Add(Attribute::ZExt);
    } else {
      return false;
    }
    return true;
  };
  FunctionType *Armv7 = Out.F->getFunctionType();
  bool Known = Extend(
      Armv7->getReturnType(), "", [&](auto K) { return Air->hasRetAttribute(K); },
      [&](auto K) { Out.F->addRetAttr(K); });
  for (unsigned I = 0; I < Armv7->getNumParams(); ++I) {
    Known &= Extend(
        Armv7->getParamType(I), Out.C[I], [&](auto K) { return Air->hasParamAttribute(I, K); },
        [&](auto K) { Out.F->addParamAttr(I, K); });
  }
  return Known;
}

const Callee *Lift::callee(StringRef Name, std::string &Problem) {
  if (auto It = Callees.find(Name); It != Callees.end()) {
    return &It->second;
  }
  auto Fail = [&](const Twine &What) {
    Problem = What.str();
    return nullptr;
  };

  Callee Out;
  bool Lifted = (bool)T.find("lift", Name);
  Table::Match R = Lifted ? T.find("lift", Name) : T.find("call", Name);
  static const std::map<StringRef, Callee::Kind> Kinds = {
      {"nop", Callee::Nop}, {"zero", Callee::Zero}, {"trap", Callee::Trap}, {"probe", Callee::Probe}};
  if (auto It = R && !Lifted ? Kinds.find(R.R->Value) : Kinds.end(); It != Kinds.end()) {
    Out.K = It->second;
    return &(Callees[Name] = Out);
  }

  Function *Air = A.Defined.lookup(Name);
  // Without a prefix a lifted function replaces AIR's of its name at link time, which only an override row
  // makes possible for a strong one; a weak one would lose its body to ours without an error.
  if (Lifted && Prefix.empty() && Air && (R.R->Value != "-" || Air->isWeakForLinker())) {
    return Fail(Name + " is lifted without a prefix and AIR defines it: only a strong AIR function "
                       "lifted with value - may be replaced");
  }

  FunctionType *Armv7;
  if (R && R.R->Value != "-") {
    Out.Fp35 = functionType(M, R.R->Value, R.R->Where, Out.SRet, Out.Only);
    int SRet;
    std::map<unsigned, int64_t> Only;
    Armv7 = R.R->Armv7 == "-" ? Out.Fp35 : functionType(M, R.R->Armv7, R.R->Where, SRet, Only);
  } else if (Air) {
    Armv7 = Air->getFunctionType();
    for (unsigned I = 0; I < Air->arg_size(); ++I) {
      if (Air->hasParamAttribute(I, Attribute::StructRet)) {
        Out.SRet = I;
      } else if (Air->hasParamAttribute(I, Attribute::ByVal)) {
        return Fail(Name + " takes a byval argument");
      }
    }
  } else {
    return Fail("calls " + Name + ", which AIR does not define and no lift or call row covers");
  }

  if (std::string Wrong = nameParameters(Out, Name, Armv7); !Wrong.empty()) {
    return Fail(Wrong);
  }
  if (!Out.Fp35) {
    Out.Fp35 = widened(Out, Armv7);
  }
  if (!agree(Out.Fp35, Armv7)) {
    return Fail(Name + ": its armv7 type differs from its FP35 type in more than an i32 for an i64");
  }
  if (std::string Wrong = checkParameters(Out, Name); !Wrong.empty()) {
    return Fail(Wrong);
  }
  Out.F = cast<Function>(M.getOrInsertFunction(((Lifted ? Prefix : "") + Name).str(), Armv7).getCallee());
  if (!extendNarrow(Out, Air)) {
    return Fail(Name +
                ": a narrow integer needs the AIR declaration or a mangled name to say how it extends");
  }

  if (Table::Match Pointee = T.find("result", Name)) {
    Out.Result = obj(Pointee.value());
  }
  if (Out.SRet >= 0 && Out.Result.K == Val::Obj) {
    Out.C[Out.SRet] = Out.Result.Type + "*";
  }
  return &(Callees[Name] = Out);
}
