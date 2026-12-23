// arm64 instructions as LLVM IR. The simpler ones are in function_lifter.h.
#include "function_lifter.h"
#include "llvm/IR/Intrinsics.h"

FunctionLifter::Place FunctionLifter::member(Value *Base, const std::string &Type, int64_t Off,
                                             unsigned Bytes, Value *Index, unsigned Shift) {
  Place P;
  P.Ty = B.getIntNTy(8 * Bytes);
  if (scalar(Type)) {
    P.Ptr = B.CreateConstGEP1_64(I8, Base, Off);
    if (Index) {
      P.Ptr = B.CreateGEP(I8, P.Ptr, B.CreateShl(Index, Shift));
    }
    return P;
  }
  if (word(Type)) {
    if (Bytes != 8 || Off % 8 || (Index && Shift != 3)) {
      error("accesses " + Type + " other than as whole 8-byte words");
    }
    P.Ty = Type.back() == '*' ? (llvm::Type *)B.getPtrTy() : I32;
    P.Ptr = B.CreateConstGEP1_64(P.Ty, Base, Off / 8);
    if (Index) {
      P.Ptr = B.CreateGEP(P.Ty, P.Ptr, Index);
    }
    P.Word = true;
    if (Type.back() == '*') {
      P.Loaded = obj(StringRef(Type).drop_back());
    }
    return P;
  }
  std::string Key = fieldKey(Type, Off);
  P.Ptr = Base;
  if (!Off && Bytes == 8 && !Index && L.T.find("vtable", Type)) {
    if (Witness) {
      Witness->Fields.insert(Type);
    }
    P.Ty = B.getPtrTy();
    P.Word = true;
    P.Loaded = {Val::VTable, 0, Type};
    return P;
  }
  if (Witness) {
    Witness->Fields.insert(Key);
  }
  std::optional<Field> Fd = L.field(Type, Off);
  if (!Fd) {
    return error("no field row for " + Key), P;
  }
  StringRef V = Fd->Value;
  if (V == "absent") {
    if (Index) {
      error("index into " + Type);
    }
    P.Absent = true;
    return P;
  }
  if (V.consume_front("base:")) {
    return Index ? (error("index into " + Type), P) : member(Base, V.str(), 0, Bytes, nullptr, 0);
  }
  SmallVector<Value *, 6> Idx{ConstantInt::get(I32, 0)};
  if (V.consume_front("obj:")) {
    // What a member object starts with is its own first member.
    if (Index) {
      return error("index into the member object " + Key), P;
    }
    for (unsigned I : Fd->Path) {
      Idx.push_back(ConstantInt::get(I32, I));
    }
    return member(B.CreateInBoundsGEP(Fd->Struct, Base, Idx), V.str(), 0, Bytes, nullptr, 0);
  }
  if (Index) {
    const Lift::Element *E = L.element(Type);
    if (Witness) {
      Witness->Scales.insert({Type, 1ull << Shift});
    }
    if (!E || (1u << Shift) != E->Size) {
      error("index scaled by " + Twine(1u << Shift) + " into " + Type + ", which no sizeof row gives");
    }
    Idx[0] = Index;
  }
  for (unsigned I : Fd->Path) {
    Idx.push_back(ConstantInt::get(I32, I));
  }
  P.Ptr = B.CreateInBoundsGEP(Fd->Struct, Base, Idx);
  P.Ty = Fd->Leaf;
  unsigned LeafBytes = L.M.getDataLayout().getTypeStoreSize(Fd->Leaf);
  if (V == "-") {
    if (LeafBytes != Bytes || Fd->Leaf->isPointerTy()) {
      error(Key + " is accessed with " + Twine(Bytes) + " bytes but its armv7 type is " + Twine(LeafBytes));
    }
  } else {
    P.Word = true;
    if (Bytes != 8 || LeafBytes != 4) {
      error(Key + " is a word but is accessed with " + Twine(Bytes) + " bytes");
    }
    if (V.consume_front("ptr:")) {
      P.Loaded = obj(V);
    }
  }
  return P;
}

std::pair<Value *, Val> FunctionLifter::interior(Value *Base, const std::string &Type, int64_t Off) {
  std::string Key = fieldKey(Type, Off);
  if (Witness) {
    Witness->Fields.insert(Key);
  }
  std::optional<Field> Fd = L.field(Type, Off);
  if (!Fd || !Fd->Struct) {
    return error("no field row for " + Key + ", whose address is taken"), std::pair(Base, Val{Val::Any});
  }
  SmallVector<Value *, 6> Idx{ConstantInt::get(I32, 0)};
  for (unsigned I : Fd->Path) {
    Idx.push_back(ConstantInt::get(I32, I));
  }
  StringRef V = Fd->Value;
  unsigned LeafBytes = Fd->Leaf->isSized() ? L.M.getDataLayout().getTypeStoreSize(Fd->Leaf) : 0;
  // A member of the same width is a C scalar of that size; a word is a long or a pointer.
  static const char *const Scalars[] = {"", "char", "short", "", "int", "", "", "", "long long"};
  std::string Pointee = V.consume_front("obj:")   ? V.str()
                        : V.consume_front("ptr:") ? V.str() + "*"
                        : V == "word"             ? "long"
                        : Fd->Leaf->isFloatTy()   ? "float"
                        : Fd->Leaf->isDoubleTy()  ? "double"
                        : LeafBytes <= 8          ? Scalars[LeafBytes]
                                                  : "";
  if (Pointee.empty()) {
    error("the address of " + Key + " has no FP35 type");
  }
  return {B.CreateInBoundsGEP(Fd->Struct, Base, Idx), obj(Pointee)};
}

FunctionLifter::Place FunctionLifter::place(const MemOperand &Mem, unsigned Bytes, bool Load) {
  const Val Base = kind(Mem.Base);
  Place P;
  P.Ty = B.getIntNTy(8 * Bytes);
  if (Base.K == Val::Frame) {
    int64_t Off = Base.Off + Mem.Imm;
    P.Volatile = true;
    if (Mem.Index) {
      return P.Ptr = B.CreateGEP(I8, frame(Off), B.CreateShl(indexValue(Mem), Mem.IndexShift)), P;
    }
    if (Final && (Off < Deepest || Off + Bytes > Incoming)) {
      error("frame access at " + Twine(Off) + " is outside the frame of " + Twine(-Deepest));
    }
    if (Witness) {
      Witness->Touched.insert(Off);
    }
    if (auto [Start, Type] = object(Off); !Type.empty()) {
      P = member(frame(Start), Type, Off - Start, Bytes, nullptr, 0);
      P.Volatile = true;
      return P;
    }
    P.Ptr = frame(Off);
    if (auto It = S.Slots.find(Off); Load && Bytes == 8 && It != S.Slots.end()) {
      P.Loaded = It->second;
    }
    return P;
  }
  if (Base.K == Val::Obj) {
    return member(pointer(get(Mem.Base)), Base.Type, Mem.Imm, Bytes, Mem.Index ? indexValue(Mem) : nullptr,
                  Mem.IndexShift);
  }
  P.Ptr = pointer(ConstantInt::get(I64, 0));
  if (Base.K == Val::Data) {
    uint64_t A = Base.Off + Mem.Imm;
    auto [Begin, End] = L.constant(A);
    if (!Load || !Begin || A + Bytes > End) {
      return error("accesses FP35 data at " + hex(A) + " that is not read-only"), P;
    }
    P.Ptr = constant(A);
    if (Mem.Index) {
      P.Ptr = B.CreateGEP(I8, P.Ptr, B.CreateShl(indexValue(Mem), Mem.IndexShift));
    }
    return P;
  }
  return error("memory access through an untyped base"), P;
}

void FunctionLifter::memoryAccess(const Insn &In, const Memory &Mem) {
  const Val Base = kind(Mem.Mem.Base);
  bool Whole = Mem.Load && !Mem.Pair && Mem.Acc.Bytes == 8 && !Mem.Mem.Index && !Mem.Mem.Writeback &&
               !reg(Mem.First).Fp;
  if (Whole && Base.K == Val::Page) {
    // A GOT entry stands for the symbol it is bound to.
    const std::string *Name = L.Img.import(Base.Off + Mem.Mem.Imm);
    if (!Name) {
      error("loads from " + hex(Base.Off + Mem.Mem.Imm) + ", which is no GOT entry of an import");
    }
    return set(reg(Mem.First), ConstantInt::get(I64, 0), Name ? Val{Val::Import, 0, *Name} : Val{Val::Any});
  }
  if (Whole && Base.K == Val::Import) {
    Table::Match R = L.T.find("data", Base.Type);
    if (!R || R.R->Value != "word" || Mem.Mem.Imm) {
      return error("reads the imported variable " + Base.Type + ", which no data row covers"),
             set(reg(Mem.First), ConstantInt::get(I64, 0));
    }
    return set(reg(Mem.First), B.CreateZExt(B.CreateLoad(I32, L.M.getOrInsertGlobal(Base.Type, I32)), I64));
  }
  if (Whole && Base.K == Val::VTable) {
    // The slot of the same virtual function in AIR's vtable.
    const std::string &VTable = L.T.find("vtable", Base.Type).R->Armv7;
    StringRef Symbol = StringRef(VTable).split(':').second;
    auto It = L.Img.Symbols.find(Symbol);
    const unsigned AddressPoint = 16;
    const std::string *Name = It == L.Img.Symbols.end()
                                  ? nullptr
                                  : L.Img.function(support::endian::read64le(
                                        L.Img.bytes(It->second + AddressPoint + Mem.Mem.Imm, 8).data()));
    // A function that a row turns into nothing is not looked for there.
    std::string Problem;
    if (const Callee *Known = Name ? L.callee(*Name, Problem) : nullptr; Known && Known->K != Callee::Call) {
      return set(reg(Mem.First), ConstantInt::get(I64, 0), {Val::Import, 0, *Name});
    }
    std::optional<unsigned> Slot = Name ? L.A.slot(VTable, *Name) : std::nullopt;
    if (!Slot) {
      return error("virtual function " + Twine(Mem.Mem.Imm / 8) + " of " + Base.Type +
                   (Name ? ", " + *Name + "," : "") + " is not in AIR's " + Symbol),
             set(reg(Mem.First), ConstantInt::get(I64, 0));
    }
    Value *Entry = B.CreateConstGEP1_32(B.getPtrTy(), pointer(get(Mem.Mem.Base)), *Slot);
    return set(reg(Mem.First), address(B.CreateLoad(B.getPtrTy(), Entry)), {Val::Func, 0, *Name});
  }

  // Both places before either register changes: a load may overwrite its own base.
  unsigned N = Mem.Pair ? 2 : 1;
  Place P[2];
  Value *V[2] = {};
  for (unsigned K = 0; K < N; ++K) {
    MemOperand Op = Mem.Mem;
    Op.Imm += K * Mem.Acc.Bytes;
    P[K] = place(Op, Mem.Acc.Bytes, Mem.Load);
  }
  Type *Bits = B.getIntNTy(8 * Mem.Acc.Bytes);
  for (unsigned K = 0; K < N; ++K) {
    Reg R = reg(Mem.First + K);
    if (Mem.Load) {
      if (P[K].Absent) {
        V[K] = ConstantInt::get(Bits, 0);
        continue;
      }
      LoadInst *Load = B.CreateAlignedLoad(P[K].Ty, P[K].Ptr, Align(1), P[K].Volatile);
      V[K] = Load;
      if (P[K].Word) {
        V[K] = B.CreateZExt(P[K].Ty->isPointerTy() ? B.CreatePtrToInt(Load, I32) : Load, I64);
      } else if (!P[K].Ty->isIntegerTy()) {
        V[K] = B.CreateBitCast(Load, Bits);
      }
      continue;
    }
    // A word place keeps the low half only, so that is all the register needs to hold.
    Value *Stored = R.Fp        ? B.CreateBitCast(getFp(R), Bits)
                    : P[K].Word ? get({R.Idx, 32})
                                : B.CreateTrunc(get(R), Bits);
    if (controlled()) {
      Stored = B.CreateXor(Stored,
                           ConstantInt::get(Stored->getType(), R.Fp ? 1ull << (8 * Mem.Acc.Bytes - 1) : 1));
    }
    if (P[K].Absent) {
      continue;
    }
    if (P[K].Ty->isPointerTy()) {
      Stored = B.CreateIntToPtr(Stored, P[K].Ty);
    } else if (P[K].Ty != Stored->getType()) {
      Stored = B.CreateBitCast(Stored, P[K].Ty);
    }
    B.CreateAlignedStore(Stored, P[K].Ptr, Align(1), P[K].Volatile);
    if (Base.K != Val::Frame || Mem.Mem.Index) {
      continue;
    }
    // What the lifter knows of a frame slot is what the last store put there.
    int64_t Off = Base.Off + Mem.Mem.Imm + K * Mem.Acc.Bytes;
    dropIf(S.Slots, [&](auto &E) { return E.first < Off + (int64_t)Mem.Acc.Bytes && E.first + 8 > Off; });
    if (Mem.Acc.Bytes == 8 && !R.Fp && kind(R).K >= Val::Imm) {
      S.Slots[Off] = kind(R);
    }
  }
  if (int64_t W = Mem.Mem.Writeback) {
    for (unsigned K = 0; Mem.Load && K < N; ++K) {
      if (!reg(Mem.First + K).Fp && reg(Mem.First + K).Idx == Mem.Mem.Base.Idx) {
        error("a load with writeback into its own base");
      }
    }
    if (Base.K != Val::Frame) {
      error("writeback to a base outside the frame");
    }
    set(Mem.Mem.Base, address(frame(Base.Off + W)), {Val::Frame, Base.Off + W});
  }
  for (unsigned K = 0; Mem.Load && K < N; ++K) {
    Reg R = reg(Mem.First + K);
    if (R.Fp) {
      setFp(R, B.CreateBitCast(V[K], R.Bits == 64 ? B.getDoubleTy() : B.getFloatTy()));
    } else {
      set(R,
          Mem.Acc.Signed ? B.CreateSExtOrTrunc(V[K], B.getIntNTy(R.Bits))
                         : B.CreateZExtOrTrunc(V[K], B.getIntNTy(R.Bits)),
          P[K].Loaded);
    }
  }
}

void FunctionLifter::alu(const Insn &In) {
  StringRef Op = In.Op;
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
  if (!Bits || !(Op == "ri" || Op == "rs" || (Arith && (Op == "rx" || Op == "rx64")))) {
    return error("unsupported instruction");
  }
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
  if (Bits == 64 && !SetsFlags && Arith && K) {
    int64_t Delta = Name == "ADD" ? *K : -*K;
    if (VA.K == Val::Frame) {
      if (Witness) {
        Witness->Touched.insert(VA.Off + Delta);
      }
      return set(D, address(frame(VA.Off + Delta)), {Val::Frame, VA.Off + Delta});
    }
    if (VA.K == Val::Page || VA.K == Val::Data) {
      uint64_t A = VA.Off + Delta;
      auto [Begin, End] = L.constant(A);
      if (!Begin || (VA.K == Val::Data && L.constant(VA.Off).first != Begin)) {
        const std::string *Function = L.Img.function(A);
        error(Function ? "takes the address of the function " + *Function
                       : "forms the address " + hex(A) + ", which is not read-only data the module copies");
        return set(D, ConstantInt::get(I64, 0));
      }
      return set(D, address(constant(A)), {Val::Data, (int64_t)A});
    }
    if (VA.K == Val::Obj && Delta && scalar(VA.Type) != 1) {
      auto [Ptr, Pointee] = interior(pointer(get(N)), VA.Type, Delta);
      return set(D, address(Ptr), Pointee);
    }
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
    Value *Zero = ConstantInt::get(R->getType(), 0);
    Value *Cy = B.getFalse(), *V = B.getFalse();
    if (Arith) {
      bool Add = Name == "ADD";
      Cy = Add ? B.CreateExtractValue(B.CreateBinaryIntrinsic(Intrinsic::uadd_with_overflow, A, Y), 1)
               : B.CreateICmpUGE(A, Y);
      V = B.CreateExtractValue(
          B.CreateBinaryIntrinsic(Add ? Intrinsic::sadd_with_overflow : Intrinsic::ssub_with_overflow, A, Y),
          1);
    }
    setFlags(B.CreateICmpSLT(R, Zero), B.CreateICmpEQ(R, Zero), Cy, V);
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
    // An index: bytes add as they are, an array of any other type steps by its size here.
    bool Swapped = VA.K != Val::Obj;
    const Val &Ptr = Swapped ? VM : VA;
    unsigned Shift = Op == "rs" ? In.imm(3) & 63 : In.imm(3) & 7;
    uint64_t Size = L.size(Ptr.Type);
    if (scalar(Ptr.Type) == 1 && (Plain || !Swapped)) {
      T = Ptr;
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
      T = Ptr;
    }
  }
  set(D, R, T);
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
  auto Clobber = [&] {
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
  };
  if (!Callee) {
    return error(Problem), Clobber();
  }
  if (Callee->K == Callee::Probe) {
    return;
  }
  if (Callee->K == Callee::Nop) {
    return Clobber();
  }
  if (Callee->K == Callee::Zero) {
    return Clobber(), set({0, 64}, ConstantInt::get(I64, 0), {Val::Imm});
  }
  if (Callee->K == Callee::Trap) {
    B.CreateIntrinsic(Intrinsic::trap, {}, {});
    B.CreateUnreachable();
    return;
  }
  FunctionType *FT = Callee->F->getFunctionType();
  SmallVector<Value *, 8> Args;
  walk(*Callee, [&](unsigned I, Loc At) {
    Type *T = Callee->Fp35->getParamType(I), *Here = FT->getParamType(I);
    bool Fp = T->isFloatTy() || T->isDoubleTy();
    Val Kind{Val::Any};
    Value *V;
    if (At.In == Loc::Stack) {
      if (S.X[SP].K != Val::Frame) {
        return error("stack argument with sp outside the frame");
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
    if (auto It = Callee->Only.find(I); It != Callee->Only.end() && !(Kind == Val{Val::Imm, It->second})) {
      error("passes other than the constant " + Twine(It->second) + " to " + Name + ", whose parameter " +
            Twine(I) + " takes only that");
    }
    StringRef C = Callee->C[I];
    if (Kind.K == Val::Obj && C.ends_with("*") && !L.fits(Kind.Type, C.drop_back())) {
      error("passes a pointer to " + Kind.Type + " to " + Name + ", whose parameter " + Twine(I) + " is a " +
            C);
    } else if (Witness && Kind.K == Val::Obj && C.ends_with("*") && Kind.Type != C.drop_back()) {
      Witness->Fields.insert(fieldKey(Kind.Type, 0));  // a base class is used as one
    }
    // A pointer to bytes may be the end of a buffer, which is where the next object of the frame starts.
    if (StringRef Type = C.drop_back(C.ends_with("*")); Kind.K == Val::Frame && Type != C && Type != "void") {
      std::string &Known = Objects.try_emplace(Kind.Off, Type.str()).first->second;
      if (scalar(Known) == 1) {
        Known = Type.str();
      } else if (Known != Type && scalar(Type) != 1) {
        error("the frame object at " + Twine(Kind.Off) + " is passed as " + Known + " and as " + Type);
      }
    }
    Args.push_back(Here->isPointerTy() ? pointer(V)
                   : Here->isArrayTy() ? B.CreateInsertValue(PoisonValue::get(Here), B.CreateTrunc(V, I32), 0)
                   : Here->isIntegerTy() ? B.CreateTrunc(V, Here)
                                         : V);
  });
  if (FT->isVarArg()) {
    error("calls the variadic " + Name);
  }
  if (Args.size() < FT->getNumParams()) {
    return Clobber();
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
  Clobber();
  Type *RT = FT->getReturnType(), *Fp35 = Callee->Fp35->getReturnType();
  Val Result = !L.T.find("lift", Name) ? Callee->Result : Witness ? L.facts(Name).Result : L.returns(Name);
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
  else if (RT->isIntegerTy(32) && Callee->Result.K == Val::Obj) {
    set({0, 64}, B.CreateZExt(CI, I64), Result);
  } else if (RT->isIntegerTy()) {
    set({0, 64}, B.CreateZExt(Callee->F->getAttributes().hasRetAttr(Attribute::SExt) ? B.CreateSExt(CI, I32)
                                                                                     : B.CreateZExt(CI, I32),
                              I64));
    S.X[0] = {Val::Low};
  } else if (!RT->isVoidTy()) {
    error(Name + " returns a type no rule passes");
  }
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
