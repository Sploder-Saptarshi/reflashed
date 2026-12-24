// Integer and floating-point arithmetic, and what an integer sum points to.
#include "function_lifter.h"
#include "llvm/IR/Intrinsics.h"

namespace {

// ADD, SUB, AND, ORR, EOR, BIC, ORN or EON, with or without S, on X or W registers
struct AluOp {
  StringRef Name, Form;  // Form: ri, rs or rx
  bool SetsFlags, Arith;
  unsigned Bits;  // 0: none of these
};

AluOp parseAlu(StringRef Op) {
  static const char *const Ops[] = {"ADD", "SUB", "AND", "ORR", "EOR", "BIC", "ORN", "EON"};
  StringRef Name;
  for (StringRef O : Ops) {
    if (Op.consume_front(O)) {
      Name = O;
      break;
    }
  }
  bool SetsFlags = Op.consume_front("S");
  unsigned Bits = Op.consume_front("X") ? 64 : Op.consume_front("W") ? 32 : 0;
  bool Arith = Name == "ADD" || Name == "SUB";
  if (!(Op == "ri" || Op == "rs" || (Arith && (Op == "rx" || Op == "rx64")))) {
    Bits = 0;
  }
  return {Name, Op, SetsFlags, Arith, Bits};
}

}  // namespace

void FunctionLifter::alu(const Insn &In) {
  const AluOp Kind = parseAlu(In.Op);
  if (!Kind.Bits) {
    return error("unsupported instruction");
  }
  const StringRef Name = Kind.Name, Op = Kind.Form;
  const bool SetsFlags = Kind.SetsFlags, Arith = Kind.Arith;
  const unsigned Bits = Kind.Bits;
  Reg D = general(0), N = general(1), M = Op == "ri" ? Reg() : general(2);
  const Val VA = kind(N), VM = kind(M);
  bool Plain = Op == "ri" || !In.imm(3);
  // An address the lifter follows: its run-time value is made from where it points, not from the register.
  std::optional<int64_t> K;
  if (Op == "ri") {
    K = Arith ? In.imm(2) << In.imm(3) : (int64_t)logicalImmediate(In.imm(2), Bits);
  } else if (VM.K == Val::Imm && Plain && Op != "rx") {
    K = VM.Off;
  }
  if (Bits == 64 && !SetsFlags && Arith && K && followAddress(D, N, VA, Name == "ADD" ? *K : -*K)) {
    return;
  }
  if (Name == "SUB" && D.Idx != ZR && VA.K == Val::Obj && VM.K == Val::Obj && scalar(VA.Type) != 1) {
    error("a difference of pointers to " + VA.Type + " counts in FP35's size of it");
  }

  Value *A = get(N), *Y;
  if (Op == "ri") {
    Y = ConstantInt::get(B.getIntNTy(Bits), *K);
  } else if (Op == "rs") {
    Y = shifted(get(M), In.imm(3));
  } else {
    Y = B.CreateShl(extended(get(M), In.imm(3) >> 3 & 7, Bits), In.imm(3) & 7);
  }
  if (Name == "BIC" || Name == "ORN" || Name == "EON") {
    Y = B.CreateNot(Y);
  }
  Value *R = Name == "ADD"                    ? B.CreateAdd(A, Y)
             : Name == "SUB"                  ? B.CreateSub(A, Y)
             : Name == "AND" || Name == "BIC" ? B.CreateAnd(A, Y)
             : Name == "ORR" || Name == "ORN" ? B.CreateOr(A, Y)
                                              : B.CreateXor(A, Y);
  if (SetsFlags) {
    setArithmeticFlags(Name == "ADD", Arith, A, Y, R);
  }

  Val T{Val::Any};
  if (Bits != 64 || SetsFlags) {
  } else if (Name == "ORR" && N.Idx == ZR && Plain) {
    // a move
    T = Op == "ri" ? Val{Val::Imm, *K} : VM;
  } else if (Arith && K && VA.K == Val::Imm) {
    T = {Val::Imm, Name == "ADD" ? VA.Off + *K : VA.Off - *K};
  } else if (Arith && K && VA.K == Val::Obj) {
    T = VA;  // a pointer to bytes, which moves freely, or one that stays
  } else if (Name == "ADD" && Op == "rs" && Plain && (VA.K == Val::Frame) != (VM.K == Val::Frame)) {
    T = obj("char");  // a byte of the frame at an index
  } else if (Name == "ADD" && !K && (VA.K == Val::Obj || VM.K == Val::Obj)) {
    T = indexPointer(In, Op, A, VA, VM, M, Plain, R);
  }
  set(D, R, T);
}

// Adding a constant to an address that the lifter follows: its run-time value is made from where it points,
// not from the register. False: VA is no such address
bool FunctionLifter::followAddress(Reg D, Reg N, const Val &VA, int64_t Delta) {
  if (VA.K == Val::Frame) {
    if (Witness) {
      Witness->Touched.insert(VA.Off + Delta);
    }
    set(D, address(frame(VA.Off + Delta)), {Val::Frame, VA.Off + Delta});
    return true;
  }
  if (VA.K == Val::Page || VA.K == Val::Data) {
    uint64_t A = VA.Off + Delta;
    auto [Begin, End] = L.constant(A);
    if (!Begin || (VA.K == Val::Data && L.constant(VA.Off).first != Begin)) {
      const std::string *Function = L.Img.function(A);
      error(Function ? "takes the address of the function " + *Function
                     : "forms the address " + hex(A) + ", which is not read-only data the module copies");
      set(D, ConstantInt::get(I64, 0));
      return true;
    }
    set(D, address(constant(A)), {Val::Data, (int64_t)A});
    return true;
  }
  if (VA.K == Val::Obj && Delta && scalar(VA.Type) != 1) {
    auto [Ptr, Pointee] = interior(pointer(get(N)), VA.Type, Delta);
    set(D, address(Ptr), Pointee);
    return true;
  }
  return false;
}

void FunctionLifter::setArithmeticFlags(bool Add, bool Arith, Value *A, Value *Y, Value *R) {
  Value *Zero = ConstantInt::get(R->getType(), 0);
  Value *Cy = B.getFalse(), *V = B.getFalse();
  if (Arith) {
    Cy = Add ? B.CreateExtractValue(B.CreateBinaryIntrinsic(Intrinsic::uadd_with_overflow, A, Y), 1)
             : B.CreateICmpUGE(A, Y);
    V = B.CreateExtractValue(
        B.CreateBinaryIntrinsic(Add ? Intrinsic::sadd_with_overflow : Intrinsic::ssub_with_overflow, A, Y),
        1);
  }
  setFlags(B.CreateICmpSLT(R, Zero), B.CreateICmpEQ(R, Zero), Cy, V);
}

// An ADD of an index to a pointer: bytes add as they are, an array of any other type steps by its size here,
// so then R is made again. Returns what the sum points to
Val FunctionLifter::indexPointer(const Insn &In, StringRef Op, Value *A, const Val &VA, const Val &VM, Reg M,
                                 bool Plain, Value *&R) {
  bool Swapped = VA.K != Val::Obj;
  const Val &Ptr = Swapped ? VM : VA;
  unsigned Shift = Op == "rs" ? In.imm(3) & 63 : In.imm(3) & 7;
  uint64_t Size = L.size(Ptr.Type);
  if (scalar(Ptr.Type) == 1 && (Plain || !Swapped)) {
    return Ptr;
  } else if (Swapped || (Op == "rs" && In.imm(3) >> 6) || !Size || (1ull << Shift) != Size) {
    error("indexes " + Ptr.Type + " with a scale that is not its size");
  } else {
    if (Witness) {
      Witness->Scales.insert({Ptr.Type, Size});
    }
    Value *Idx = Op == "rs" ? B.CreateTrunc(get(M), I32) : extended(get(M), In.imm(3) >> 3 & 7, 32);
    const Lift::Element *E = L.element(Ptr.Type);
    Type *Step = E ? (Type *)E->Struct : word(Ptr.Type) ? (Type *)I32 : B.getIntNTy(8 * Size);
    R = address(B.CreateGEP(Step, pointer(A), Idx));
    return Ptr;
  }
  return {Val::Any};
}

void FunctionLifter::floating(const Insn &In) {
  StringRef Op = In.Op;
  Type *Double = B.getDoubleTy(), *Float = B.getFloatTy();
  auto Binary = [&](Instruction::BinaryOps Kind) {
    setFp(reg(0), B.CreateBinOp(Kind, getFp(reg(1)), getFp(reg(2))));
  };
  if (Op == "FADDDrr" || Op == "FADDSrr") {
    return Binary(Instruction::FAdd);
  }
  if (Op == "FSUBDrr" || Op == "FSUBSrr") {
    return Binary(Instruction::FSub);
  }
  if (Op == "FMULDrr" || Op == "FMULSrr") {
    return Binary(Instruction::FMul);
  }
  if (Op == "FDIVDrr" || Op == "FDIVSrr") {
    return Binary(Instruction::FDiv);
  }
  if (Op == "FMOVDr" || Op == "FMOVSr") {
    return setFp(reg(0), getFp(reg(1)));
  }
  if (Op == "FNEGDr" || Op == "FNEGSr") {
    return setFp(reg(0), B.CreateFNeg(getFp(reg(1))));
  }
  if (Op == "FABSDr" || Op == "FABSSr") {
    return setFp(reg(0), B.CreateUnaryIntrinsic(Intrinsic::fabs, getFp(reg(1))));
  }
  if (Op == "FSQRTDr" || Op == "FSQRTSr") {
    return setFp(reg(0), B.CreateUnaryIntrinsic(Intrinsic::sqrt, getFp(reg(1))));
  }
  if (Op == "FMOVXDr" || Op == "FMOVWSr") {
    return setFp(reg(0), B.CreateBitCast(get(general(1)), Op == "FMOVXDr" ? Double : Float));
  }
  if (Op == "FMOVDXr" || Op == "FMOVSWr") {
    return set(general(0), B.CreateBitCast(getFp(reg(1)), B.getIntNTy(reg(1).Bits)));
  }
  if (Op == "FMOVD0" || Op == "FMOVS0") {
    return setFp(reg(0), ConstantFP::get(Op == "FMOVD0" ? Double : Float, 0));
  }
  if (Op == "FMOVDi" || Op == "FMOVSi") {
    // The 8-bit immediate abcdefgh is the float with sign a, exponent NOT(b) bbbbb cd and fraction efgh.
    uint32_t Imm = In.imm(1), Wide = Imm >> 6 & 1;
    uint32_t Bits = (Imm >> 7) << 31 | (Wide ^ 1) << 30 | (Wide ? 0x1Fu : 0) << 25 | (Imm >> 4 & 3) << 23 |
                    (Imm & 15) << 19;
    return setFp(reg(0), ConstantFP::get(Op == "FMOVDi" ? Double : Float, bit_cast<float>(Bits)));
  }
  if (Op == "FCVTDSr") {
    return setFp(reg(0), B.CreateFPExt(getFp(reg(1)), Double));
  }
  if (Op == "FCVTSDr") {
    return setFp(reg(0), B.CreateFPTrunc(getFp(reg(1)), Float));
  }
  Type *To = reg(0).Bits == 64 ? Double : Float;
  if (Op.starts_with("SCVTFU") && Op.ends_with("ri")) {
    return setFp(reg(0), B.CreateSIToFP(get(general(1)), To));
  }
  if (Op.starts_with("UCVTFU") && Op.ends_with("ri")) {
    return setFp(reg(0), B.CreateUIToFP(get(general(1)), To));
  }
  if ((Op.starts_with("FCVTZSU") || Op.starts_with("FCVTZUU")) && Op.ends_with("r")) {
    Reg D = general(0);
    Value *X = getFp(reg(1));
    return set(D, B.CreateIntrinsic(Op[5] == 'S' ? Intrinsic::fptosi_sat : Intrinsic::fptoui_sat,
                                    {B.getIntNTy(D.Bits), X->getType()}, {X}));
  }
  if (Op == "FCMPDrr" || Op == "FCMPSrr" || Op == "FCMPDri" || Op == "FCMPSri" || Op == "FCMPEDrr" ||
      Op == "FCMPEDri") {
    Value *X = getFp(reg(0)), *Y = Op.ends_with("rr") ? getFp(reg(1)) : ConstantFP::get(X->getType(), 0);
    return setFlags(B.CreateFCmpOLT(X, Y), B.CreateFCmpOEQ(X, Y), B.CreateFCmpUGE(X, Y),
                    B.CreateFCmpUNO(X, Y));
  }
  error("unsupported instruction");
}
