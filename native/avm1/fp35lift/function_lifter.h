#pragma once

#include "lift.h"
#include "llvm/IR/IRBuilder.h"

// Lifts one decoded function: a forward pass to a fixed point types every register and frame slot, and the
// last pass emits the IR. Earlier passes emit into a scratch block that is thrown away.
class FunctionLifter {
  Lift &L;
  const Decoder &Dec;
  Code C;
  Function *F;
  const Callee &Self;
  // set to learn what the function touches; nothing is reported and its IR is thrown away
  Facts *Witness;
  LLVMContext &Ctx;
  IRBuilder<> B;
  IntegerType *I1, *I8, *I32, *I64;
  AllocaInst *Xs = nullptr, *Vs = nullptr, *Nzcv = nullptr, *Frame = nullptr;
  GetElementPtrInst *Top = nullptr;  // the sp at entry
  std::map<uint64_t, BasicBlock *> Blocks;
  // frame offset -> the FP35 type of the object a callee takes there
  std::map<int64_t, std::string> Objects;
  State S;
  bool Final = false;
  int64_t Deepest = 0, Incoming = 0;
  std::optional<Val> Ret;
  const Insn *Cur = nullptr;

  void error(const Twine &Msg) {
    if (Final) {
      L.error(C.Name + ": " + (Cur ? Dec.text(*Cur) : "entry") + ": " + Msg);
    }
  }

  Value *slot(AllocaInst *File, unsigned I) {
    return B.CreateConstInBoundsGEP2_32(File->getAllocatedType(), File, 0, I);
  }

  bool controlled() const { return Cur && Control == Cur->Op; }

  // Registers. W reads truncate, W writes zero the upper half.
  Value *get(Reg R) {
    if (R.Idx == ZR) {
      return ConstantInt::get(B.getIntNTy(R.Bits), 0);
    }
    Val::Kind K = S.X[R.Idx].K;
    std::string Name = (R.Idx == SP ? "sp" : "x" + std::to_string(R.Idx));
    if (K == Val::Dead) {
      error(Name + " is read but holds no value: it is undefined at entry or after a call");
    } else if (K == Val::Page || K == Val::Import) {
      error(Name + " holds an address that has no run-time value");
    } else if (K == Val::Low && R.Bits == 64) {
      error(Name + " is read whole, but only its low 32 bits are defined");
    }
    Value *V = B.CreateLoad(I64, slot(Xs, R.Idx));
    return R.Bits == 64 ? V : B.CreateTrunc(V, I32);
  }

  void set(Reg R, Value *V, Val T = {Val::Any}) {
    if (R.Idx == ZR) {
      return;
    }
    if (controlled()) {
      V = B.CreateXor(V, ConstantInt::get(V->getType(), 1));
    }
    B.CreateStore(R.Bits == 64 ? V : B.CreateZExt(V, I64), slot(Xs, R.Idx));
    S.X[R.Idx] = R.Bits == 64 ? T : Val{Val::Word};
    if (R.Idx == SP && T.K == Val::Frame) {
      Deepest = std::min(Deepest, T.Off);
    } else if (R.Idx == SP) {
      error("sp leaves the frame");
    }
  }

  // Floating-point registers hold their bits; an s write zeroes the upper half.
  Value *getFp(Reg R) {
    if (!(S.Fp >> R.Idx & 1)) {
      error("d" + Twine(R.Idx) + " is read but holds no value");
    }
    Value *Bits = B.CreateLoad(I64, slot(Vs, R.Idx));
    return R.Bits == 64 ? B.CreateBitCast(Bits, B.getDoubleTy())
                        : B.CreateBitCast(B.CreateTrunc(Bits, I32), B.getFloatTy());
  }

  void setFp(Reg R, Value *V) {
    Value *Bits = B.CreateZExt(B.CreateBitCast(V, B.getIntNTy(R.Bits)), I64);
    if (controlled()) {
      Bits = B.CreateXor(Bits, ConstantInt::get(I64, 1ull << (R.Bits - 1)));
    }
    B.CreateStore(Bits, slot(Vs, R.Idx));
    S.Fp |= 1u << R.Idx;
  }

  Reg reg(unsigned N) {
    auto R = Dec.reg(*Cur, N);
    if (!R) {
      error("operand " + Twine(N) + " is not a supported register"), R = Reg();
    }
    return *R;
  }

  Reg general(unsigned N) {
    Reg R = reg(N);
    if (R.Fp) {
      error("operand " + Twine(N) + " is a floating-point register"), R = Reg();
    }
    return R;
  }

  const Val &kind(Reg R) {
    static const Val Zero{Val::Imm};
    return R.Idx == ZR ? Zero : S.X[R.Idx];
  }

  Value *pointer(Value *X) { return B.CreateIntToPtr(B.CreateTrunc(X, I32), B.getPtrTy()); }

  Value *address(Value *P) { return B.CreateZExt(B.CreatePtrToInt(P, I32), I64); }

  Value *frame(int64_t Off) { return B.CreateConstGEP1_64(I8, Top, Off); }

  Value *constant(uint64_t A) {
    auto [Begin, End] = L.constant(A);
    return B.CreateConstInBoundsGEP1_64(I8, L.copy(Begin, End), A - Begin);
  }

  void setFlags(Value *N, Value *Z, Value *Cy, Value *V) {
    if (controlled()) {
      Z = B.CreateNot(Z);
    }
    for (auto [I, Flag] : enumerate(std::array{N, Z, Cy, V})) {
      B.CreateStore(Flag, slot(Nzcv, I));
    }
    S.Flags = true;
  }

  Value *cond(unsigned CC) {
    if (!S.Flags) {
      error("the flags are read but hold no comparison: a call leaves them undefined");
    }
    if (controlled() && Cur->Op == "Bcc" && CC == 13) {
      CC = 11;
    }
    auto Flag = [&](unsigned I) { return B.CreateLoad(I1, slot(Nzcv, I)); };
    Value *N = Flag(0), *Z = Flag(1), *Cy = Flag(2), *V = Flag(3), *R;
    switch (CC >> 1) {
    case 0: R = Z; break;
    case 1: R = Cy; break;
    case 2: R = N; break;
    case 3: R = V; break;
    case 4: R = B.CreateAnd(Cy, B.CreateNot(Z)); break;
    case 5: R = B.CreateICmpEQ(N, V); break;
    case 6: R = B.CreateAnd(B.CreateNot(Z), B.CreateICmpEQ(N, V)); break;
    default: return B.getTrue();
    }
    return CC & 1 ? B.CreateNot(R) : R;
  }

  // The second operand of a shifted or extended register form; Imm is the shift or extend operand.
  Value *shifted(Value *V, int64_t Imm) {
    unsigned Amount = Imm & 63, Type = Imm >> 6 & 7, Bits = V->getType()->getIntegerBitWidth();
    if (!Amount) {
      return V;
    }
    switch (Type) {
    case 0: return B.CreateShl(V, Amount);
    case 1: return B.CreateLShr(V, Amount);
    case 2: return B.CreateAShr(V, Amount);
    case 3:
      return B.CreateIntrinsic(Intrinsic::fshr, {V->getType()},
                               {V, V, ConstantInt::get(V->getType(), Amount % Bits)});
    }
    error("unsupported shift");
    return V;
  }

  // Extend type 0-3 takes the low 8, 16, 32 or 64 bits unsigned, 4-7 signed; a w register has no more
  // than 32.
  Value *extended(Value *V, unsigned Type, unsigned Bits) {
    unsigned From = std::min(8u << (Type & 3), V->getType()->getIntegerBitWidth());
    Value *T = B.CreateTrunc(V, B.getIntNTy(From));
    return Type & 4 ? B.CreateSExtOrTrunc(T, B.getIntNTy(Bits)) : B.CreateZExtOrTrunc(T, B.getIntNTy(Bits));
  }

  // Where a memory access goes.
  struct Place {
    Value *Ptr = nullptr;  // null with Absent
    Type *Ty = nullptr;  // the type kept there
    bool Word = false;  // the 8 FP35 bytes are the 4 of Ty
    bool Absent = false;  // AIR has no such member
    bool Volatile = false;  // in the frame
    // what an 8-byte load yields
    Val Loaded{Val::Any};
  };

  Place member(Value *Base, const std::string &Type, int64_t Off, unsigned Bytes, Value *Index,
               unsigned Shift);
  Place place(const MemOperand &Mem, unsigned Bytes, bool Load);

  Value *indexValue(const MemOperand &Mem) {
    Value *I = get(*Mem.Index);
    return B.CreateTrunc(Mem.Extend ? extended(I, Mem.Extend == 2 ? 6 : 2, 64) : I, I32);
  }

  // The typed object of the frame that holds Off, as {its start, its type}.
  std::pair<int64_t, std::string> object(int64_t Off) {
    auto It = Objects.upper_bound(Off);
    if (It == Objects.begin()) {
      return {};
    }
    --It;
    uint64_t Size = L.size(It->second);
    if (!Size) {
      error("the frame object at " + Twine(It->first) + " is a " + It->second +
            ", which no sizeof row describes");
    }
    return (uint64_t)(Off - It->first) < Size ? std::pair<int64_t, std::string>(*It)
                                              : std::pair<int64_t, std::string>();
  }

  // The address of the member of an object of FP35 type Type that FP35 keeps Off bytes in, and what it points
  // to.
  std::pair<Value *, Val> interior(Value *Base, const std::string &Type, int64_t Off);

  // The AAPCS64 place of each parameter of a function, as Darwin packs the stack.
  struct Loc {
    enum { X, V, Stack } In;

    int64_t N;  // the register, or the offset from sp
    unsigned Size = 8;  // on the stack
  };

  template <class Fn> void walk(const Callee &Callee, Fn Each) {
    unsigned NextX = 0, NextV = 0;
    int64_t Stack = 0;
    for (unsigned I = 0; I < Callee.Fp35->getNumParams(); ++I) {
      Type *T = Callee.Fp35->getParamType(I);
      bool Fp = T->isFloatTy() || T->isDoubleTy();
      if (!Fp && !T->isPointerTy() && !T->isIntegerTy() && T != ArrayType::get(I32, 1)) {
        error("parameter " + Twine(I) + " of " + Callee.F->getName() + " has a type no rule passes");
      } else if ((int)I == Callee.SRet) {
        Each(I, Loc{Loc::X, 8});
      } else if (Fp ? NextV < 8 : NextX < 8) {
        Each(I, Fp ? Loc{Loc::V, NextV++} : Loc{Loc::X, NextX++});
      } else {
        unsigned Size = T->isIntegerTy() || Fp ? std::max<unsigned>(T->getPrimitiveSizeInBits() / 8, 1) : 8;
        Stack = alignTo(Stack, Size);
        Each(I, Loc{Loc::Stack, Stack, Size});
        Stack += Size;
      }
    }
  }

  static unsigned bits(Type *T) { return T->isIntegerTy() ? T->getIntegerBitWidth() : 64; }

  void createState(BasicBlock *Entry);
  std::map<uint64_t, State> findStates(BasicBlock *Entry);
  void typeBlock(uint64_t A, const State &AtStart);
  void removeScratchBlocks(BasicBlock *Entry);
  void emitFunction(const std::map<uint64_t, State> &Ins);
  void checkObjectSizes();
  void checkPreservedRegisters(const Insn &In, const std::optional<Memory> &Mem);
  void branch(const Insn &In);
  void jumpThroughTable(const Insn &In);
  void directCall(const Insn &In);
  void indirectCall();
  void pageAddress(const Insn &In);
  void nearAddress(const Insn &In);
  void moveWide(const Insn &In);
  void bitfield(const Insn &In);
  void shiftByRegister(const Insn &In);
  void conditionalSelect(const Insn &In);
  bool followAddress(Reg D, Reg N, const Val &VA, int64_t Delta);
  void setArithmeticFlags(bool Add, bool Arith, Value *A, Value *Y, Value *R);
  Val indexPointer(const Insn &In, StringRef Op, Value *A, const Val &VA, const Val &VM, Reg M, bool Plain,
                   Value *&R);
  void enter();
  void alu(const Insn &In);
  void memoryAccess(const Insn &In, const Memory &Mem);
  void floating(const Insn &In);
  void call(const std::string &Name, Value *Target);
  Value *loadArgument(const std::string &Name, const Callee &Callee, unsigned I, Loc At, Val &Kind);
  void checkArgument(const std::string &Name, const Callee &Callee, unsigned I, const Val &Kind);
  void noteFrameObject(const Callee &Callee, unsigned I, const Val &Kind);
  void setResult(const std::string &Name, const Callee &Callee, CallInst *CI);
  void clobber();
  void loadImportAddress(const Memory &Mem, const Val &Base);
  void loadImportedVariable(const Memory &Mem, const Val &Base);
  void loadVirtualFunction(const Memory &Mem, const Val &Base);
  Value *loadFrom(const Place &From, Type *Bits);
  void storeTo(const Place &To, const Memory &Mem, unsigned K, const Val &Base);
  void writeBack(const Memory &Mem, const Val &Base);
  void returnFrom();
  void instruction(const Insn &In);

public:
  FunctionLifter(Lift &L, Code Code, Function *F, const Callee &Self, Facts *Witness)
      : L(L), Dec(L.Dec), C(std::move(Code)), F(F), Self(Self), Witness(Witness), Ctx(F->getContext()),
        B(Ctx), I1(B.getInt1Ty()), I8(B.getInt8Ty()), I32(B.getInt32Ty()), I64(B.getInt64Ty()) {}

  Val run();
};
