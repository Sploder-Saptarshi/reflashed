// Which instruction does what, branches, calls and moves, and the passes over a function. Registers and flags
// are in function_lifter.h, arithmetic in arithmetic.cpp, loads and stores in memory.cpp.
#include "function_lifter.h"
#include "llvm/IR/Intrinsics.h"

void FunctionLifter::instruction(const Insn &In) {
  Cur = &In;
  StringRef Op = In.Op;
  if (Final && !Witness) {
    ++L.Opcodes[Op.str()];
  }
  auto Mem = memory(Dec, In);
  checkPreservedRegisters(In, Mem);
  if (Mem) {
    memoryAccess(In, *Mem);
  } else if (isBranch(Op)) {
    branch(In);
  } else if (Op == "BR") {
    jumpThroughTable(In);
  } else if (Op == "BL") {
    directCall(In);
  } else if (Op == "BLR") {
    indirectCall();
  } else if (Op == "RET") {
    if (general(0).Idx != LR) {
      error("returns through another register");
    }
    returnFrom();
  } else if (Op == "ADRP") {
    pageAddress(In);
  } else if (Op == "ADR") {
    nearAddress(In);
  } else if (Op.starts_with("MOVZ") || Op.starts_with("MOVN") || Op.starts_with("MOVK")) {
    moveWide(In);
  } else if (Op == "UBFMWri" || Op == "UBFMXri" || Op == "SBFMWri" || Op == "SBFMXri") {
    bitfield(In);
  } else if (Op.starts_with("LSLV") || Op.starts_with("LSRV") || Op.starts_with("ASRV") ||
             Op.starts_with("RORV")) {
    shiftByRegister(In);
  } else if (Op.starts_with("CSEL") || Op.starts_with("CSINC") || Op.starts_with("CSINV") ||
             Op.starts_with("CSNEG")) {
    conditionalSelect(In);
  } else if (Op.starts_with("F") || Op.starts_with("SCVTF") || Op.starts_with("UCVTF")) {
    floating(In);
  } else {
    alu(In);
  }
}

// The registers that a callee preserves: what is in them can't be found by a stack scan
void FunctionLifter::checkPreservedRegisters(const Insn &In, const std::optional<Memory> &Mem) {
  for (unsigned I = 0; I < In.I.getNumOperands(); ++I) {
    auto R = Dec.reg(In, I);
    if (!R) {
      continue;
    }
    bool IsPreserved = R->Fp ? R->Idx >= 8 && R->Idx <= 15 : R->Idx >= 19 && R->Idx <= 28;
    if (IsPreserved && !(Mem && Mem->Pair && kind(Mem->Mem.Base).K == Val::Frame)) {
      error("x19-x28 and d8-d15 hold values across calls outside the frame, where a stack scan cannot see "
            "them");
    }
  }
}

// B, Bcc, CBZ, CBNZ, TBZ and TBNZ
void FunctionLifter::branch(const Insn &In) {
  StringRef Op = In.Op;
  if (Op == "B") {
    B.CreateBr(Blocks.at(branchTarget(In)));
    return;
  }
  Value *Taken;
  if (Op == "Bcc") {
    Taken = cond(In.imm(0));
  } else if (Op.starts_with("CB")) {
    Value *IsZero = B.CreateIsNull(get(general(0)));
    Taken = Op.starts_with("CBZ") ? IsZero : B.CreateNot(IsZero);
  } else {
    Value *V = get(general(0));
    Value *IsZero = B.CreateIsNull(B.CreateAnd(V, ConstantInt::get(V->getType(), 1ULL << In.imm(1))));
    Taken = Op.starts_with("TBZ") ? IsZero : B.CreateNot(IsZero);
  }
  B.CreateCondBr(Taken, Blocks.at(branchTarget(In)), Blocks.at(In.Addr + 4));
}

// The compare that decode() matched bounds the index, so no other entry of the table is reachable
void FunctionLifter::jumpThroughTable(const Insn &In) {
  const Code::Table &Table = C.Tables.at(In.Addr);
  BasicBlock *Beyond = BasicBlock::Create(Ctx, "", F);
  IRBuilder<>(Beyond).CreateUnreachable();
  SwitchInst *Switch = B.CreateSwitch(B.CreateSub(get(general(0)), address(constant(Table.Base))), Beyond);
  std::set<int32_t> Seen;
  for (int32_t Entry : Table.Entries) {
    if (Seen.insert(Entry).second) {
      Switch->addCase(cast<ConstantInt>(ConstantInt::get(I64, Entry)), Blocks.at(Table.Base + Entry));
    }
  }
}

void FunctionLifter::directCall(const Insn &In) {
  uint64_t Target = branchTarget(In);
  const std::string *Name = L.Img.function(Target);
  if (!Name) {
    Name = L.Img.import(Target);
  }
  if (!Name) {
    return error("call to " + hex(Target) + ", which is no FP35 function");
  }
  call(*Name, nullptr);
}

void FunctionLifter::indirectCall() {
  const Val Target = kind(general(0));
  if (Target.K != Val::Func && Target.K != Val::Import) {
    return error("indirect call through a register that holds no known function");
  }
  call(Target.Type, Target.K == Val::Func ? get(general(0)) : nullptr);
}

void FunctionLifter::pageAddress(const Insn &In) {
  uint64_t Page = (In.Addr & ~0xFFFULL) + (In.imm(1) << 12);
  set(general(0), ConstantInt::get(I64, 0), {Val::Page, (int64_t)Page});
}

void FunctionLifter::nearAddress(const Insn &In) {
  uint64_t A = In.Addr + In.imm(1);
  if (!L.constant(A).first) {
    return error("forms the address " + hex(A) + ", which is not read-only data the module copies");
  }
  set(general(0), address(constant(A)), {Val::Data, (int64_t)A});
}

// MOVZ, MOVN, and MOVK, which keeps the other bits
void FunctionLifter::moveWide(const Insn &In) {
  Reg D = general(0);
  bool Keeps = In.Op.starts_with("MOVK");
  unsigned Shift = In.imm(Keeps ? 3 : 2) & 63;
  uint64_t Imm = (uint64_t)In.imm(Keeps ? 2 : 1) << Shift, Mask = 0xFFFFULL << Shift;
  Val Old = Keeps ? kind(D) : Val{Val::Imm};
  if (In.Op.starts_with("MOVN")) {
    Imm = ~Imm;
  }
  Type *T = B.getIntNTy(D.Bits);
  Value *V = Keeps ? B.CreateOr(B.CreateAnd(get(D), ConstantInt::get(T, ~Mask)), ConstantInt::get(T, Imm))
                   : ConstantInt::get(T, Imm);
  int64_t Known = Keeps ? (Old.Off & ~Mask) | Imm : Imm;
  set(D, V, Old.K == Val::Imm ? Val{Val::Imm, Known} : Val{Val::Any});
}

// UBFM and SBFM: shifts, extensions and bit field moves
void FunctionLifter::bitfield(const Insn &In) {
  Reg D = general(0), N = general(1);
  unsigned Width = D.Bits, Low = In.imm(2), High = In.imm(3);
  bool Signed = In.Op[0] == 'S';
  // A field inside the low half reads the w register: after a 32-bit result, that half is all there is.
  Value *V = get({N.Idx, High < 32 ? 32u : N.Bits});
  V = B.CreateZExt(V, B.getIntNTy(Width));
  Value *Top = B.CreateShl(V, Width - 1 - High);  // the field's highest bit at the top
  auto Down = [&](unsigned Amount) { return Signed ? B.CreateAShr(Top, Amount) : B.CreateLShr(Top, Amount); };
  // the field [High:Low] moves to bit 0, or [High:0] to bit Width - Low
  set(D, High >= Low ? Down(Width - 1 - High + Low) : B.CreateShl(Down(Width - 1 - High), Width - Low));
}

void FunctionLifter::shiftByRegister(const Insn &In) {
  StringRef Op = In.Op;
  Reg D = general(0);
  Value *V = get(general(1));
  Value *Amount = B.CreateURem(get(general(2)), ConstantInt::get(B.getIntNTy(D.Bits), D.Bits));
  Value *Result;
  if (Op.starts_with("LSLV")) {
    Result = B.CreateShl(V, Amount);
  } else if (Op.starts_with("LSRV")) {
    Result = B.CreateLShr(V, Amount);
  } else if (Op.starts_with("ASRV")) {
    Result = B.CreateAShr(V, Amount);
  } else {
    Result = B.CreateIntrinsic(Intrinsic::fshr, {V->getType()}, {V, V, Amount});
  }
  set(D, Result);
}

// CSEL, CSINC, CSINV and CSNEG
void FunctionLifter::conditionalSelect(const Insn &In) {
  StringRef Op = In.Op;
  Reg D = general(0);
  Value *Otherwise = get(general(2));
  if (Op.starts_with("CSINC")) {
    Otherwise = B.CreateAdd(Otherwise, ConstantInt::get(Otherwise->getType(), 1));
  } else if (Op.starts_with("CSINV")) {
    Otherwise = B.CreateNot(Otherwise);
  } else if (Op.starts_with("CSNEG")) {
    Otherwise = B.CreateNeg(Otherwise);
  }
  set(D, B.CreateSelect(cond(In.imm(3)), get(general(1)), Otherwise));
}

Val FunctionLifter::run() {
  for (auto &[A, Succ] : C.Blocks) {
    Blocks[A] = BasicBlock::Create(Ctx, hex(A), F);
  }
  BasicBlock *Entry = BasicBlock::Create(Ctx, "entry", F, Blocks.begin()->second);
  createState(Entry);
  Final = true;  // the arguments are placed once, and their problems reported
  enter();
  Final = false;
  emitFunction(findStates(Entry));
  checkObjectSizes();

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

// The registers, flags and frame as allocas. The frame's size is filled in when it is known
void FunctionLifter::createState(BasicBlock *Entry) {
  B.SetInsertPoint(Entry);
  Xs = B.CreateAlloca(ArrayType::get(I64, 32), nullptr, "x");
  Vs = B.CreateAlloca(ArrayType::get(I64, 32), nullptr, "v");
  Nzcv = B.CreateAlloca(ArrayType::get(I1, 4), nullptr, "nzcv");
  Frame = B.CreateAlloca(I8, ConstantInt::get(I32, 16), "frame");
  Frame->setAlignment(Align(16));
  Top = cast<GetElementPtrInst>(B.CreateGEP(I8, Frame, ConstantInt::get(I32, 16), "top"));
}

// Forward typing to a fixed point, again whenever it finds another object in the frame. Returns what holds at
// the start of each block that can be reached
std::map<uint64_t, State> FunctionLifter::findStates(BasicBlock *Entry) {
  const State AtEntry = S;
  std::map<uint64_t, State> Ins;
  for (std::optional<std::map<int64_t, std::string>> Known; Known != Objects;) {
    Known = Objects;
    Ins = {{C.Begin, AtEntry}};
    std::set<uint64_t> Work{C.Begin};
    while (!Work.empty()) {
      uint64_t A = *Work.begin();
      Work.erase(Work.begin());
      typeBlock(A, Ins.at(A));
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
    removeScratchBlocks(Entry);
  }
  return Ins;
}

// Leaves in S what holds at the block's end; the IR goes into a block that is thrown away
void FunctionLifter::typeBlock(uint64_t A, const State &AtStart) {
  BasicBlock *Scratch = BasicBlock::Create(Ctx, "", F);
  B.SetInsertPoint(Scratch);
  S = AtStart;
  for (auto It = C.Insns.find(A); It != C.Insns.end(); ++It) {
    instruction(It->second);
    if (B.GetInsertBlock()->getTerminator() || C.Blocks.count(It->first + 4) ||
        !C.Insns.count(It->first + 4)) {
      break;
    }
  }
}

// Scratch blocks and what they reach: everything but the entry and the blocks of the function
void FunctionLifter::removeScratchBlocks(BasicBlock *Entry) {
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

// The last pass: the IR that stays
void FunctionLifter::emitFunction(const std::map<uint64_t, State> &Ins) {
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
}

// An AIR callee builds its own layout of an object in the room that FP35's frame has for FP35's
void FunctionLifter::checkObjectSizes() {
  for (auto &[Off, Type] : Objects) {
    if (const Lift::Element *E = L.element(Type);
        E && L.M.getDataLayout().getTypeAllocSize(E->Struct) > E->Size) {
      L.error(C.Name + ": the frame object at " + Twine(Off) + " is a " + Type +
              ", which is larger in AIR than the " + Twine(E->Size) + " bytes FP35 keeps for it");
    }
  }
}
