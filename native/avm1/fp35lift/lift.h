// The whole run: which function is lifted how, and what the tables say of its callees and types.
#pragma once

#include "air.h"
#include "cpp_types.h"
#include "image.h"
#include "instructions.h"
#include "table.h"
#include "values.h"
#include "llvm/AsmParser/Parser.h"
#include "llvm/Support/SourceMgr.h"
#include <set>

// The decoded reachable code of one FP35 function, split into blocks.
struct Code {
  std::string Name;
  uint64_t Begin = 0, End = 0;
  std::map<uint64_t, Insn> Insns;
  std::map<uint64_t, std::vector<uint64_t>> Blocks;  // block start -> successors

  struct Table {
    uint64_t Base;
    std::vector<int32_t> Entries;
  };

  std::map<uint64_t, Table> Tables;  // br address -> the jump table it reads
};

// A function as lifted code calls it or is called.
struct Callee {
  enum Kind { Call, Nop, Zero, Trap, Probe } K = Call;

  Function *F = nullptr;  // the armv7 function
  // its type as FP35 passes it: an i64 where the armv7 type has an i32 for a long
  FunctionType *Fp35 = nullptr;
  int SRet = -1;  // the parameter that arrives in x8
  std::vector<std::string> C;  // the C++ type of each parameter, or "" where the name does not say
  std::map<unsigned, int64_t> Only;  // the one constant a row lets lifted code pass for a parameter
  // what a pointer result points to
  Val Result{Val::Any};
};

// What the typing of an FP35 function shows it to touch: the evidence a witness gives.
struct Facts {
  std::set<std::string> Fields;  // field keys it accesses or takes the address of
  std::set<std::pair<std::string, uint64_t>> Scales;  // types it indexes, with the scale
  std::map<int64_t, std::string> Objects;  // the typed objects in its frame
  // the frame offsets it accesses or takes the address of
  std::set<int64_t> Touched;
  // what its pointer result points to
  Val Result{Val::Any};
};

class Lift {
public:
  const Image &Img;
  const Decoder &Dec;
  LLVMContext &Ctx;
  Air &A;
  Module M;
  Table T;
  std::string Prefix;
  std::map<std::string, Field> Fields;  // by the key of the field row

  struct Element {
    StructType *Struct;
    uint64_t Size;
  };

  std::map<std::string, Element> Elements;  // by the key of the sizeof row
  StringMap<Val> Returns;
  StringMap<Callee> Callees;
  StringMap<Facts> Witnessed;
  std::set<std::string> Lifting;
  std::map<uint64_t, uint64_t> JumpTables;  // base -> size in bytes
  std::map<uint64_t, GlobalVariable *> Copies;
  std::map<std::string, unsigned> Opcodes;
  bool Quiet = false;

  Lift(const Image &Img, const Decoder &Dec, LLVMContext &Ctx, Air &A)
      : Img(Img), Dec(Dec), Ctx(Ctx), A(A), M("fp35", Ctx) {
    M.setDataLayout(A.Modules.front()->getDataLayout());
    M.setTargetTriple(A.Modules.front()->getTargetTriple());
  }

  std::set<std::string> Reported;

  void error(const Twine &Msg) {
    if (Quiet || !Reported.insert(Msg.str()).second) {
      return;
    }
    errs() << "fp35lift: " << Msg << "\n";
    ++Errors;
  }

  // An LLVM function type from a row; `ptr sret` marks the parameter SRet, and a number after a parameter's
  // type is the one value it takes, kept in Only.
  FunctionType *functionType(StringRef Text, StringRef Where, int &SRet, std::map<unsigned, int64_t> &Only) {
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
    return T->isPointerTy() || T->isIntegerTy(32) ||
           T == ArrayType::get(Type::getInt32Ty(T->getContext()), 1);
  }

  // How lifted code calls Name, or Problem.
  const Callee *callee(StringRef Name, std::string &Problem) {
    if (auto It = Callees.find(Name); It != Callees.end()) {
      return &It->second;
    }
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
      return Problem = (Name + " is lifted without a prefix and AIR defines it: only a strong AIR function "
                               "lifted with value - may be replaced")
                           .str(),
             nullptr;
    }
    FunctionType *Armv7;
    if (R && R.R->Value != "-") {
      Out.Fp35 = functionType(R.R->Value, R.R->Where, Out.SRet, Out.Only);
      int SRet;
      std::map<unsigned, int64_t> Only;
      Armv7 = R.R->Armv7 == "-" ? Out.Fp35 : functionType(R.R->Armv7, R.R->Where, SRet, Only);
    } else if (Air) {
      Armv7 = Air->getFunctionType();
      for (unsigned I = 0; I < Air->arg_size(); ++I) {
        if (Air->hasParamAttribute(I, Attribute::StructRet)) {
          Out.SRet = I;
        } else if (Air->hasParamAttribute(I, Attribute::ByVal)) {
          return Problem = (Name + " takes a byval argument").str(), nullptr;
        }
      }
    } else {
      return Problem = ("calls " + Name + ", which AIR does not define and no lift or call row covers").str(),
             nullptr;
    }

    Mangled Name0 = mangled(Name);
    unsigned Fixed = Armv7->getNumParams() - (Out.SRet >= 0);
    if (Name0.Known && Fixed == Name0.Params.size() + 1 && !Name0.Class.empty()) {
      Name0.Params.insert(Name0.Params.begin(), Name0.Class + "*");
    }
    if (Name0.Known && (Fixed != Name0.Params.size() || Name0.Variadic != Armv7->isVarArg())) {
      return Problem = (Name + " has " + Twine(Name0.Params.size()) + " parameters by its name and " +
                        Twine(Fixed) + " by its type")
                           .str(),
             nullptr;
    }
    Out.C = Name0.Known ? Name0.Params : std::vector<std::string>(Fixed);
    if (Out.SRet >= 0) {
      Out.C.insert(Out.C.begin() + Out.SRet, "");
    }
    if (!Out.Fp35) {
      std::vector<Type *> Params(Armv7->param_begin(), Armv7->param_end());
      for (unsigned I = 0; I < Params.size(); ++I) {
        if (Params[I]->isIntegerTy(32) && (Out.C[I] == "long" || Out.C[I] == "unsigned long")) {
          Params[I] = Type::getInt64Ty(Ctx);
        }
      }
      Out.Fp35 = FunctionType::get(Armv7->getReturnType(), Params, Armv7->isVarArg());
    }
    auto Narrowed = [&](Type *Fp35, Type *Here) {
      return Fp35 == Here || (Fp35->isIntegerTy(64) && Here->isIntegerTy(32));
    };
    bool Same = Out.Fp35->getNumParams() == Armv7->getNumParams() &&
                Narrowed(Out.Fp35->getReturnType(), Armv7->getReturnType());
    for (unsigned I = 0; Same && I < Armv7->getNumParams(); ++I) {
      Same = Narrowed(Out.Fp35->getParamType(I), Armv7->getParamType(I));
    }
    if (!Same) {
      return Problem =
                 (Name + ": its armv7 type differs from its FP35 type in more than an i32 for an i64").str(),
             nullptr;
    }
    for (unsigned I = 0; I < Out.C.size(); ++I) {
      if (!passes(Out.C[I], Out.Fp35->getParamType(I))) {
        return Problem = (Name + ": parameter " + Twine(I) + " is " + Out.C[I] +
                          " by its name, which its type contradicts")
                             .str(),
               nullptr;
      }
      // An object that registers cannot carry is passed by reference.
      if (Out.Fp35->getParamType(I)->isPointerTy() && !Out.C[I].empty() && Out.C[I].back() != '*') {
        Out.C[I] += '*';
      }
    }

    // Integers narrower than 32 bits cross the wasm ABI extended, as AIR declares them or as their C type
    // says.
    Out.F = cast<Function>(M.getOrInsertFunction(((Lifted ? Prefix : "") + Name).str(), Armv7).getCallee());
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
    bool Extended = Extend(
        Armv7->getReturnType(), "", [&](auto K) { return Air->hasRetAttribute(K); },
        [&](auto K) { Out.F->addRetAttr(K); });
    for (unsigned I = 0; I < Armv7->getNumParams(); ++I) {
      Extended &= Extend(
          Armv7->getParamType(I), Out.C[I], [&](auto K) { return Air->hasParamAttribute(I, K); },
          [&](auto K) { Out.F->addParamAttr(I, K); });
    }
    if (!Extended) {
      return Problem =
                 (Name +
                  ": a narrow integer needs the AIR declaration or a mangled name to say how it extends")
                     .str(),
             nullptr;
    }
    if (Table::Match Pointee = T.find("result", Name)) {
      Out.Result = obj(Pointee.value());
    }
    if (Out.SRet >= 0 && Out.Result.K == Val::Obj) {
      Out.C[Out.SRet] = Out.Result.Type + "*";
    }
    return &(Callees[Name] = Out);
  }

  // The lifted copy of FP35 read-only bytes [B, E).
  GlobalVariable *copy(uint64_t B, uint64_t E) {
    GlobalVariable *&G = Copies[B];
    if (!G) {
      G = new GlobalVariable(
          M, ArrayType::get(Type::getInt8Ty(Ctx), E - B), true, GlobalValue::PrivateLinkage,
          ConstantDataArray::getRaw(Img.bytes(B, E - B), E - B, Type::getInt8Ty(Ctx)), "fp35." + hex(B));
    }
    return G;
  }

  std::pair<uint64_t, uint64_t> constant(uint64_t C) const {
    auto It = JumpTables.upper_bound(C);
    if (It != JumpTables.begin() && C < std::prev(It)->first + std::prev(It)->second) {
      return {std::prev(It)->first, std::prev(It)->first + std::prev(It)->second};
    }
    return Img.constant(C);
  }

  std::optional<Field> field(StringRef Type, int64_t Off) const {
    Table::Match R = T.find("field", fieldKey(Type, Off));
    if (!R) {
      return std::nullopt;
    }
    Field F = Fields.at(*R.Key);
    F.Value = R.value();
    return F;
  }

  const Element *element(StringRef Type) const {
    Table::Match R = T.find("sizeof", Type);
    return R ? &Elements.at(*R.Key) : nullptr;
  }

  // The FP35 size of a type, or 0 where no row gives it.
  uint64_t size(StringRef Type) const {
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
  std::pair<std::string, std::string> starts(StringRef C) const {
    std::optional<Field> F = C.empty() || scalar(C) || word(C) ? std::nullopt : field(C, 0);
    StringRef V = F ? StringRef(F->Value) : "";
    if (V.consume_front("obj:") || V.consume_front("base:")) {
      return {V.str(), ""};
    }
    return {"", V.consume_front("ptr:") ? V.str() : ""};
  }

  // The type T where an object of the FP35 type C holds a T* first, itself or in what it starts with.
  std::string wraps(StringRef C) const {
    auto [Object, Pointee] = starts(C);
    return Object.empty() ? Pointee : wraps(Object);
  }

  // Whether a pointer to the FP35 type Have may be passed where one to Want is expected: the same type,
  // untyped bytes, a base class, a type that holds first what Have is, or for a void** anything that holds a
  // pointer first. The address of a plain scalar member has no class to compare.
  bool fits(StringRef Have, StringRef Want) const {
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
  Val held(StringRef C) const {
    std::string Pointee = wraps(C);
    return Pointee.empty() ? Val{Val::Any} : obj(Pointee);
  }

  void resolveRows();
  bool decode(StringRef Name, Code &C);
  const Facts &facts(StringRef Name);
  Val returns(StringRef Name);
  void lift(StringRef Name);
};
