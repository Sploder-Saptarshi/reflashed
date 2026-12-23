// Each instruction, and the passes over a function. The simpler instructions are in function_lifter.h.
#include "function_lifter.h"
#include "llvm/IR/Intrinsics.h"

void FunctionLifter::instruction(const Insn &In) {
  Cur = &In;
  StringRef Op = In.Op;
  if (Final && !Witness) {
    ++L.Opcodes[Op.str()];
  }
  auto Next = [&] { return Blocks.at(In.Addr + 4); };
  auto Branch = [&](Value *Taken) { B.CreateCondBr(Taken, Blocks.at(branchTarget(In)), Next()); };
  auto Mem = memory(Dec, In);
  for (unsigned I = 0; I < In.I.getNumOperands(); ++I) {
    if (auto R = Dec.reg(In, I); R && (R->Fp ? R->Idx >= 8 && R->Idx <= 15 : R->Idx >= 19 && R->Idx <= 28) &&
                                 !(Mem && Mem->Pair && kind(Mem->Mem.Base).K == Val::Frame)) {
      error("x19-x28 and d8-d15 hold values across calls outside the frame, where a stack scan cannot see "
            "them");
    }
  }
  if (Mem) {
    return memoryAccess(In, *Mem);
  }
  if (Op == "B") {
    B.CreateBr(Blocks.at(branchTarget(In)));
  } else if (Op == "Bcc") {
    Branch(cond(In.imm(0)));
  } else if (Op.starts_with("CBZ") || Op.starts_with("CBNZ")) {
    Value *Z = B.CreateIsNull(get(general(0)));
    Branch(Op.starts_with("CBZ") ? Z : B.CreateNot(Z));
  } else if (Op.starts_with("TBZ") || Op.starts_with("TBNZ")) {
    Value *V = get(general(0));
    Value *Z = B.CreateIsNull(B.CreateAnd(V, ConstantInt::get(V->getType(), 1ULL << In.imm(1))));
    Branch(Op.starts_with("TBZ") ? Z : B.CreateNot(Z));
  } else if (Op == "BR") {
    // The compare that decode() matched bounds the index, so no other entry of the table is reachable.
    const Code::Table &Tab = C.Tables.at(In.Addr);
    BasicBlock *Beyond = BasicBlock::Create(Ctx, "", F);
    IRBuilder<>(Beyond).CreateUnreachable();
    SwitchInst *SI = B.CreateSwitch(B.CreateSub(get(general(0)), address(constant(Tab.Base))), Beyond);
    std::set<int32_t> Seen;
    for (int32_t E : Tab.Entries) {
      if (Seen.insert(E).second) {
        SI->addCase(cast<ConstantInt>(ConstantInt::get(I64, E)), Blocks.at(Tab.Base + E));
      }
    }
  } else if (Op == "BL") {
    uint64_t Target = branchTarget(In);
    const std::string *Name = L.Img.function(Target);
    if (!Name) {
      Name = L.Img.import(Target);
    }
    if (!Name) {
      return error("call to " + hex(Target) + ", which is no FP35 function");
    }
    call(*Name, nullptr);
  } else if (Op == "BLR") {
    const Val Target = kind(general(0));
    if (Target.K != Val::Func && Target.K != Val::Import) {
      return error("indirect call through a register that holds no known function");
    }
    call(Target.Type, Target.K == Val::Func ? get(general(0)) : nullptr);
  } else if (Op == "RET") {
    if (general(0).Idx != LR) {
      error("returns through another register");
    }
    returnFrom();
  } else if (Op == "ADRP") {
    set(general(0), ConstantInt::get(I64, 0),
        {Val::Page, (int64_t)((In.Addr & ~0xFFFULL) + (In.imm(1) << 12))});
  } else if (Op == "ADR") {
    uint64_t A = In.Addr + In.imm(1);
    if (!L.constant(A).first) {
      return error("forms the address " + hex(A) + ", which is not read-only data the module copies");
    }
    set(general(0), address(constant(A)), {Val::Data, (int64_t)A});
  } else if (Op.starts_with("MOVZ") || Op.starts_with("MOVN") || Op.starts_with("MOVK")) {
    Reg D = general(0);
    bool K = Op.starts_with("MOVK");
    uint64_t Imm = (uint64_t)In.imm(K ? 2 : 1) << (In.imm(K ? 3 : 2) & 63),
             Mask = 0xFFFFULL << (In.imm(K ? 3 : 2) & 63);
    Val Old = K ? kind(D) : Val{Val::Imm};
    if (Op.starts_with("MOVN")) {
      Imm = ~Imm;
    }
    Type *T = B.getIntNTy(D.Bits);
    Value *V = K ? B.CreateOr(B.CreateAnd(get(D), ConstantInt::get(T, ~Mask)), ConstantInt::get(T, Imm))
                 : ConstantInt::get(T, Imm);
    set(D, V,
        Old.K == Val::Imm ? Val{Val::Imm, (int64_t)(K ? (Old.Off & ~Mask) | Imm : Imm)} : Val{Val::Any});
  } else if (Op == "UBFMWri" || Op == "UBFMXri" || Op == "SBFMWri" || Op == "SBFMXri") {
    Reg D = general(0), N = general(1);
    unsigned W = D.Bits, R = In.imm(2), Sb = In.imm(3);
    bool Signed = Op[0] == 'S';
    // A field inside the low half reads the w register: after a 32-bit result, that half is all there is.
    Value *V = get({N.Idx, Sb < 32 ? 32u : N.Bits});
    V = B.CreateZExt(V, B.getIntNTy(W));
    Value *Up = B.CreateShl(V, W - 1 - Sb);
    // the field [Sb:R] moves to bit 0
    Value *Res = Sb >= R ? (Signed ? B.CreateAShr(Up, W - 1 - Sb + R) : B.CreateLShr(Up, W - 1 - Sb + R))
                         // [Sb:0] to bit W - R
                         : B.CreateShl(Signed ? B.CreateAShr(Up, W - 1 - Sb) : B.CreateLShr(Up, W - 1 - Sb),
                                       W - R);
    set(D, Res);
  } else if (Op.starts_with("LSLV") || Op.starts_with("LSRV") || Op.starts_with("ASRV") ||
             Op.starts_with("RORV")) {
    Reg D = general(0);
    Value *V = get(general(1)),
          *Amount = B.CreateURem(get(general(2)), ConstantInt::get(B.getIntNTy(D.Bits), D.Bits));
    Value *R = Op[0] == 'L' && Op[2] == 'L' ? B.CreateShl(V, Amount)
               : Op[0] == 'L'               ? B.CreateLShr(V, Amount)
               : Op[0] == 'A'               ? B.CreateAShr(V, Amount)
                              : B.CreateIntrinsic(Intrinsic::fshr, {V->getType()}, {V, V, Amount});
    set(D, R);
  } else if (Op.starts_with("CSEL") || Op.starts_with("CSINC") || Op.starts_with("CSINV") ||
             Op.starts_with("CSNEG")) {
    Reg D = general(0);
    Value *Y = get(general(2));
    Y = Op.starts_with("CSINC")   ? B.CreateAdd(Y, ConstantInt::get(Y->getType(), 1))
        : Op.starts_with("CSINV") ? B.CreateNot(Y)
        : Op.starts_with("CSNEG") ? B.CreateNeg(Y)
                                  : Y;
    set(D, B.CreateSelect(cond(In.imm(3)), get(general(1)), Y));
  } else if (Op.starts_with("F") || Op.starts_with("SCVTF") || Op.starts_with("UCVTF")) {
    floating(In);
  } else {
    alu(In);
  }
}

Val FunctionLifter::run() {
  for (auto &[A, Succ] : C.Blocks) {
    Blocks[A] = BasicBlock::Create(Ctx, hex(A), F);
  }
  BasicBlock *Entry = BasicBlock::Create(Ctx, "entry", F, Blocks.begin()->second);
  B.SetInsertPoint(Entry);
  Xs = B.CreateAlloca(ArrayType::get(I64, 32), nullptr, "x");
  Vs = B.CreateAlloca(ArrayType::get(I64, 32), nullptr, "v");
  Nzcv = B.CreateAlloca(ArrayType::get(I1, 4), nullptr, "nzcv");
  Frame = B.CreateAlloca(I8, ConstantInt::get(I32, 16), "frame");
  Frame->setAlignment(Align(16));
  Top = cast<GetElementPtrInst>(B.CreateGEP(I8, Frame, ConstantInt::get(I32, 16), "top"));
  Final = true;  // the arguments are placed once, and their problems reported
  enter();
  Final = false;
  const State In0 = S;

  // Forward typing to a fixed point, again whenever it finds another object in the frame.
  std::map<uint64_t, State> Ins;
  for (std::optional<std::map<int64_t, std::string>> Known; Known != Objects;) {
    Known = Objects;
    Ins = {{C.Begin, In0}};
    std::set<uint64_t> Work{C.Begin};
    while (!Work.empty()) {
      uint64_t A = *Work.begin();
      Work.erase(Work.begin());
      BasicBlock *Scratch = BasicBlock::Create(Ctx, "", F);
      B.SetInsertPoint(Scratch);
      S = Ins.at(A);
      for (auto It = C.Insns.find(A); It != C.Insns.end(); ++It) {
        instruction(It->second);
        if (B.GetInsertBlock()->getTerminator() || C.Blocks.count(It->first + 4) ||
            !C.Insns.count(It->first + 4)) {
          break;
        }
      }
      for (uint64_t Succ : C.Blocks.at(A)) {
        auto [It, New] = Ins.try_emplace(Succ, S);
        State Joined = It->second;
        if (!New) {
          Joined.join(S);
        }
        if (New || !(Joined == It->second)) {
          It->second = Joined, Work.insert(Succ);
        }
      }
    }
    // Scratch blocks and what they reach: everything but the entry and the blocks of the function.
    std::set<BasicBlock *> Kept{Entry};
    for (auto &[A, BB] : Blocks) {
      Kept.insert(BB);
    }
    std::vector<BasicBlock *> Scratch;
    for (BasicBlock &BB : *F) {
      if (!Kept.count(&BB)) {
        Scratch.push_back(&BB);
      }
    }
    for (BasicBlock *BB : Scratch) {
      BB->dropAllReferences();
    }
    for (BasicBlock *BB : Scratch) {
      BB->eraseFromParent();
    }
  }

  Final = true;
  Ret.reset();
  for (auto &[A, BB] : Blocks) {
    if (!Ins.count(A)) {
      IRBuilder<>(BB).CreateUnreachable();
      continue;
    }
    B.SetInsertPoint(BB);
    S = Ins.at(A);
    for (auto It = C.Insns.find(A); It != C.Insns.end(); ++It) {
      instruction(It->second);
      if (B.GetInsertBlock()->getTerminator()) {
        break;
      }
      if (C.Blocks.count(It->first + 4)) {
        B.CreateBr(Blocks.at(It->first + 4));
        break;
      }
    }
    if (!B.GetInsertBlock()->getTerminator()) {
      B.CreateUnreachable();
    }
  }
  // An AIR callee builds its own layout of an object in the room FP35's frame has for FP35's.
  for (auto &[Off, Type] : Objects) {
    if (const Lift::Element *E = L.element(Type);
        E && L.M.getDataLayout().getTypeAllocSize(E->Struct) > E->Size) {
      L.error(C.Name + ": the frame object at " + Twine(Off) + " is a " + Type +
              ", which is larger in AIR than the " + Twine(E->Size) + " bytes FP35 keeps for it");
    }
  }
  uint64_t Size = alignTo(-Deepest, 16);
  Frame->setOperand(0, ConstantInt::get(I32, Size + alignTo(Incoming, 16)));
  Top->setOperand(1, ConstantInt::get(I32, Size));
  B.SetInsertPoint(Entry);
  B.CreateBr(Blocks.at(C.Begin));
  if (Witness) {
    Witness->Objects = Objects;
  }
  return Ret.value_or(Val{Val::Any});
}
