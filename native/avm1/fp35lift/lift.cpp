// Lifts the functions that the tables name, and learns the types of the others from their code.
#include "function_lifter.h"

Val Lift::returns(StringRef Name) {
  if (auto It = Returns.find(Name); It != Returns.end()) {
    return It->second;
  }
  if (Lifting.count(Name.str())) {
    return {Val::Any};
  }
  lift(Name);
  auto It = Returns.find(Name);
  return It == Returns.end() ? Val{Val::Any} : It->second;
}

void Lift::lift(StringRef Name) {
  if (Returns.count(Name) || Lifting.count(Name.str())) {
    return;
  }
  std::string Problem;
  const Callee *Self = callee(Name, Problem);
  if (!Self) {
    return error(Problem);
  }
  Code C;
  if (!decode(Name, C)) {
    return;
  }
  if (!Self->F->isDeclaration()) {
    return error(Name + " is lifted twice");
  }
  Lifting.insert(Name.str());
  Val Result = FunctionLifter(*this, std::move(C), Self->F, *Self, nullptr).run();
  Returns[Name] = Self->Result.K == Val::Obj ? Self->Result : Result;
  Lifting.erase(Name.str());
}

// What the typing of the FP35 function Name shows it to touch. Its type is AIR's, a row's, or read off its
// name.
const Facts &Lift::facts(StringRef Name) {
  auto [It, New] = Witnessed.try_emplace(Name);
  Facts &Seen = It->second;  // the entry stays where it is while typing adds others
  if (!New) {
    return Seen;
  }
  bool WasQuiet = std::exchange(Quiet, true);
  std::string Problem;
  Callee Self;
  if (const Callee *Known = callee(Name, Problem); Known && Known->K == Callee::Call) {
    Self = *Known;
  } else {
    Mangled N = mangled(Name);
    if (!N.Known) {
      die("the witness " + Name +
          " has no type: AIR does not define it, no row gives one, and its name is not mangled");
    }
    if (!N.Class.empty()) {
      N.Params.insert(N.Params.begin(), N.Class + "*");
    }
    std::vector<Type *> Params;
    for (const std::string &C : N.Params) {
      Params.push_back(C.back() == '*' ? (Type *)PointerType::getUnqual(Ctx)
                       : C == "float"  ? Type::getFloatTy(Ctx)
                       : C == "double" ? Type::getDoubleTy(Ctx)
                       : C == "bool"   ? Type::getInt1Ty(Ctx)
                       : scalar(C)     ? Type::getIntNTy(Ctx, 8 * scalar(C))
                                       : Type::getInt64Ty(Ctx));
    }
    Self.Fp35 = FunctionType::get(Type::getVoidTy(Ctx), Params, false);
    Self.C = N.Params;
  }
  Code C;
  if (decode(Name, C)) {
    Self.F = Function::Create(Self.F ? Self.F->getFunctionType() : Self.Fp35, GlobalValue::InternalLinkage,
                              "", M);
    Val Result = FunctionLifter(*this, std::move(C), Self.F, Self, &Seen).run();
    Seen.Result = Self.Result.K == Val::Obj ? Self.Result : Result;
    Self.F->eraseFromParent();
  }
  Quiet = WasQuiet;
  return Seen;
}
