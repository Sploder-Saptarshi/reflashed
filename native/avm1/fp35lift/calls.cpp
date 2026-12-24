// Entering a function, its calls of others, and the return.
#include "function_lifter.h"
#include "llvm/IR/Intrinsics.h"

void FunctionLifter::enter() {
  S = State();
  for (unsigned I = 19; I <= LR; ++I) {
    S.X[I] = {Val::Any};
  }
  S.X[SP] = {Val::Frame};
  B.CreateStore(address(Top), slot(Xs, SP));
  walk(Self, [&](unsigned I, Loc At) {
    Argument *Arg = F->getArg(I);
    Type *T = Self.Fp35->getParamType(I);
    StringRef C = Self.C[I];
    Value *V = Arg;
    Val Kind{Val::Any};
    if (T->isPointerTy()) {
      V = address(Arg), Kind = C.ends_with("*") ? obj(C.drop_back()) : Kind;
    } else if (T->isArrayTy()) {
      V = B.CreateZExt(B.CreateExtractValue(Arg, 0), I64), Kind = L.held(C);
    } else if (T->isIntegerTy(64)) {
      V = C == "long" ? B.CreateSExt(Arg, I64) : B.CreateZExt(Arg, I64);
    } else if (T->isIntegerTy()) {
      V = B.CreateZExt(
          F->hasParamAttribute(I, Attribute::SExt) ? B.CreateSExt(Arg, I32) : B.CreateZExt(Arg, I32), I64),
      Kind = {Val::Low};
    }
    if (At.In == Loc::Stack) {
      Incoming = std::max<int64_t>(Incoming, At.N + At.Size);
      B.CreateAlignedStore(V->getType()->isIntegerTy() ? B.CreateTrunc(V, B.getIntNTy(8 * At.Size)) : V,
                           frame(At.N), Align(1), /*isVolatile=*/true);
    } else if (At.In == Loc::V) {
      setFp({(unsigned)At.N, T->isDoubleTy() ? 64u : 32u, true}, V);
    } else {
      set({(unsigned)At.N, 64}, V, Kind);
    }
  });
}

void FunctionLifter::call(const std::string &Name, Value *Target) {
  std::string Problem;
  const Callee *Callee = L.callee(Name, Problem);
  if (!Callee) {
    return error(Problem), clobber();
  }
  if (Callee->K == Callee::Probe) {
    return;
  }
  if (Callee->K == Callee::Nop) {
    return clobber();
  }
  if (Callee->K == Callee::Zero) {
    return clobber(), set({0, 64}, ConstantInt::get(I64, 0), {Val::Imm});
  }
  if (Callee->K == Callee::Trap) {
    B.CreateIntrinsic(Intrinsic::trap, {}, {});
    B.CreateUnreachable();
    return;
  }
  FunctionType *FT = Callee->F->getFunctionType();
  SmallVector<Value *, 8> Args;
  walk(*Callee, [&](unsigned I, Loc At) {
    Val Kind{Val::Any};
    Value *V = loadArgument(Name, *Callee, I, At, Kind);
    if (!V) {
      return;
    }
    checkArgument(Name, *Callee, I, Kind);
    noteFrameObject(*Callee, I, Kind);
    Type *Here = FT->getParamType(I);
    Args.push_back(Here->isPointerTy() ? pointer(V)
                   : Here->isArrayTy() ? B.CreateInsertValue(PoisonValue::get(Here), B.CreateTrunc(V, I32), 0)
                   : Here->isIntegerTy() ? B.CreateTrunc(V, Here)
                                         : V);
  });
  if (FT->isVarArg()) {
    error("calls the variadic " + Name);
  }
  if (Args.size() < FT->getNumParams()) {
    return clobber();
  }
  // A site row: this one call (the function's name and the call's offset in it) goes to another function of
  // the same type.
  Value *To = Callee->F;
  if (Table::Match Site = Cur && !Target
                              ? L.T.find("site", C.Name + "+0x" + utohexstr(Cur->Addr - C.Begin, true))
                              : Table::Match()) {
    To = L.M.getOrInsertFunction(Site.value(), FT, Callee->F->getAttributes()).getCallee();
  }
  CallInst *CI = Target ? B.CreateCall(FT, pointer(Target), Args) : B.CreateCall(FT, To, Args);
  CI->setAttributes(Callee->F->getAttributes());
  clobber();
  setResult(Name, *Callee, CI);
}

// AIR's argument I of a call, from where FP35 passes it; Kind gets what is known of it. Null: it can't be
// read
Value *FunctionLifter::loadArgument(const std::string &Name, const Callee &Callee, unsigned I, Loc At,
                                    Val &Kind) {
  Type *T = Callee.Fp35->getParamType(I);
  bool Fp = T->isFloatTy() || T->isDoubleTy();
  Value *V;
  if (At.In == Loc::Stack) {
    if (S.X[SP].K != Val::Frame) {
      error("stack argument with sp outside the frame");
      return nullptr;
    }
    int64_t Off = S.X[SP].Off + At.N;
    if (auto It = S.Slots.find(Off); It != S.Slots.end()) {
      Kind = It->second;
    }
    V = B.CreateAlignedLoad(Fp ? T : B.getIntNTy(bits(T)), frame(Off), Align(1), /*isVolatile=*/true);
  } else if (At.In == Loc::V) {
    V = getFp({(unsigned)At.N, T->isDoubleTy() ? 64u : 32u, true});
  } else {
    Reg R{(unsigned)At.N, bits(T) == 64 ? 64u : 32u};
    Kind = kind(R);
    // A value written whole is 64 bits of the source's; a 32-bit parameter would drop half of it.
    if (R.Bits == 32 && Kind.wide()) {
      error("passes 64 bits in x" + Twine(R.Idx) + " to " + Name + ", whose parameter " + Twine(I) +
            " has 32");
    }
    V = B.CreateTrunc(get(R), B.getIntNTy(bits(T)));
  }
  return V;
}

// What a row or the parameter's C type says about an argument
void FunctionLifter::checkArgument(const std::string &Name, const Callee &Callee, unsigned I,
                                   const Val &Kind) {
  if (auto It = Callee.Only.find(I); It != Callee.Only.end() && !(Kind == Val{Val::Imm, It->second})) {
    error("passes other than the constant " + Twine(It->second) + " to " + Name + ", whose parameter " +
          Twine(I) + " takes only that");
  }
  StringRef C = Callee.C[I];
  if (Kind.K == Val::Obj && C.ends_with("*") && !L.fits(Kind.Type, C.drop_back())) {
    error("passes a pointer to " + Kind.Type + " to " + Name + ", whose parameter " + Twine(I) + " is a " +
          C);
  } else if (Witness && Kind.K == Val::Obj && C.ends_with("*") && Kind.Type != C.drop_back()) {
    Witness->Fields.insert(fieldKey(Kind.Type, 0));  // a base class is used as one
  }
}

// A frame address that is passed on: the object there has the parameter's type
void FunctionLifter::noteFrameObject(const Callee &Callee, unsigned I, const Val &Kind) {
  StringRef C = Callee.C[I];
  // A pointer to bytes may be the end of a buffer, which is where the next object of the frame starts.
  if (StringRef Type = C.drop_back(C.ends_with("*")); Kind.K == Val::Frame && Type != C && Type != "void") {
    std::string &Known = Objects.try_emplace(Kind.Off, Type.str()).first->second;
    if (scalar(Known) == 1) {
      Known = Type.str();
    } else if (Known != Type && scalar(Type) != 1) {
      error("the frame object at " + Twine(Kind.Off) + " is passed as " + Known + " and as " + Type);
    }
  }
}

// Sets x0 or d0 to what the call gave, as FP35 expects it
void FunctionLifter::setResult(const std::string &Name, const Callee &Callee, CallInst *CI) {
  FunctionType *FT = Callee.F->getFunctionType();
  Type *RT = FT->getReturnType(), *Fp35 = Callee.Fp35->getReturnType();
  Val Result = !L.T.find("lift", Name) ? Callee.Result : Witness ? L.facts(Name).Result : L.returns(Name);
  if (RT->isFloatTy() || RT->isDoubleTy()) {
    setFp({0, RT->isDoubleTy() ? 64u : 32u, true}, CI);
  } else if (RT->isPointerTy()) {
    set({0, 64}, address(CI), Result);
  } else if (RT->isArrayTy() && RT == ArrayType::get(I32, 1)) {
    set({0, 64}, B.CreateZExt(B.CreateExtractValue(CI, 0), I64), Result);
  } else if (Fp35->isIntegerTy(64)) {
    set({0, 64}, B.CreateSExt(CI, I64));
  }
  // a one-pointer object by value
  else if (RT->isIntegerTy(32) && Callee.Result.K == Val::Obj) {
    set({0, 64}, B.CreateZExt(CI, I64), Result);
  } else if (RT->isIntegerTy()) {
    set({0, 64}, B.CreateZExt(Callee.F->getAttributes().hasRetAttr(Attribute::SExt) ? B.CreateSExt(CI, I32)
                                                                                    : B.CreateZExt(CI, I32),
                              I64));
    S.X[0] = {Val::Low};
  } else if (!RT->isVoidTy()) {
    error(Name + " returns a type no rule passes");
  }
}

// What a callee may leave changed
void FunctionLifter::clobber() {
  for (unsigned I = 0; I <= LR; ++I) {
    if (I < 19 || I == LR) {
      S.X[I] = Val();
    }
  }
  S.Fp = 0;
  S.Flags = false;
  // A callee may hold the address of a slot: what survives is the type C++ gives its content, not the
  // value.
  dropIf(S.Slots, [&](auto &E) {
    Val &V = E.second;
    std::string Type = V.K == Val::Frame                           ? object(V.Off).second
                       : V.K == Val::Data && L.Img.isString(V.Off) ? "char"
                                                                   : "";
    if (V.K != Val::Obj && !Type.empty()) {
      V = obj(Type);
    }
    return V.K != Val::Obj;
  });
}

void FunctionLifter::returnFrom() {
  Type *RT = F->getReturnType(), *Fp35 = Self.Fp35->getReturnType();
  bool Pointer = RT->isPointerTy() || RT->isArrayTy();
  if (Pointer) {
    Ret = Ret && !(*Ret == S.X[0]) ? Val{Val::Any} : S.X[0];
  }
  if (RT->isVoidTy()) {
    B.CreateRetVoid();
  } else if (RT->isFloatTy() || RT->isDoubleTy()) {
    B.CreateRet(getFp({0, RT->isDoubleTy() ? 64u : 32u, true}));
  } else if (RT->isPointerTy()) {
    B.CreateRet(pointer(get({0, 64})));
  } else if (RT == ArrayType::get(I32, 1)) {
    B.CreateRet(B.CreateInsertValue(PoisonValue::get(RT), B.CreateTrunc(get({0, 64}), I32), 0));
  } else if (Fp35->isIntegerTy(64)) {
    B.CreateRet(B.CreateTrunc(get({0, 64}), RT));
  } else if (RT->isIntegerTy()) {
    if (S.X[0].wide()) {
      error("returns 64 bits in x0 as a result of 32");
    }
    B.CreateRet(B.CreateTrunc(get({0, 32}), RT));
  } else {
    error("returns a type no rule passes"), B.CreateUnreachable();
  }
}
