// Loads and stores: the places they access, by the fields and frames that the types say.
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
    return loadImportAddress(Mem, Base);
  }
  if (Whole && Base.K == Val::Import) {
    return loadImportedVariable(Mem, Base);
  }
  if (Whole && Base.K == Val::VTable) {
    return loadVirtualFunction(Mem, Base);
  }

  // Both places before either register changes: a load may overwrite its own base.
  unsigned N = Mem.Pair ? 2 : 1;
  Place P[2];
  for (unsigned K = 0; K < N; ++K) {
    MemOperand Op = Mem.Mem;
    Op.Imm += K * Mem.Acc.Bytes;
    P[K] = place(Op, Mem.Acc.Bytes, Mem.Load);
  }
  Type *Bits = B.getIntNTy(8 * Mem.Acc.Bytes);
  Value *V[2] = {};
  for (unsigned K = 0; K < N; ++K) {
    if (Mem.Load) {
      V[K] = loadFrom(P[K], Bits);
    } else {
      storeTo(P[K], Mem, K, Base);
    }
  }
  if (Mem.Mem.Writeback) {
    writeBack(Mem, Base);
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

// A GOT entry stands for the symbol it is bound to
void FunctionLifter::loadImportAddress(const Memory &Mem, const Val &Base) {
  const std::string *Name = L.Img.import(Base.Off + Mem.Mem.Imm);
  if (!Name) {
    error("loads from " + hex(Base.Off + Mem.Mem.Imm) + ", which is no GOT entry of an import");
  }
  return set(reg(Mem.First), ConstantInt::get(I64, 0), Name ? Val{Val::Import, 0, *Name} : Val{Val::Any});
}

void FunctionLifter::loadImportedVariable(const Memory &Mem, const Val &Base) {
  Table::Match R = L.T.find("data", Base.Type);
  if (!R || R.R->Value != "word" || Mem.Mem.Imm) {
    return error("reads the imported variable " + Base.Type + ", which no data row covers"),
           set(reg(Mem.First), ConstantInt::get(I64, 0));
  }
  return set(reg(Mem.First), B.CreateZExt(B.CreateLoad(I32, L.M.getOrInsertGlobal(Base.Type, I32)), I64));
}

// The slot of the same virtual function in AIR's vtable
void FunctionLifter::loadVirtualFunction(const Memory &Mem, const Val &Base) {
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

// The register's bits as loaded, before they are widened
Value *FunctionLifter::loadFrom(const Place &From, Type *Bits) {
  if (From.Absent) {
    return ConstantInt::get(Bits, 0);
  }
  LoadInst *Load = B.CreateAlignedLoad(From.Ty, From.Ptr, Align(1), From.Volatile);
  Value *V = Load;
  if (From.Word) {
    V = B.CreateZExt(From.Ty->isPointerTy() ? B.CreatePtrToInt(Load, I32) : Load, I64);
  } else if (!From.Ty->isIntegerTy()) {
    V = B.CreateBitCast(Load, Bits);
  }
  return V;
}

// Stores data register K of the instruction
void FunctionLifter::storeTo(const Place &To, const Memory &Mem, unsigned K, const Val &Base) {
  Reg R = reg(Mem.First + K);
  Type *Bits = B.getIntNTy(8 * Mem.Acc.Bytes);
  // A word place keeps the low half only, so that is all the register needs to hold.
  Value *Stored = R.Fp      ? B.CreateBitCast(getFp(R), Bits)
                  : To.Word ? get({R.Idx, 32})
                            : B.CreateTrunc(get(R), Bits);
  if (controlled()) {
    Stored = B.CreateXor(Stored,
                         ConstantInt::get(Stored->getType(), R.Fp ? 1ull << (8 * Mem.Acc.Bytes - 1) : 1));
  }
  if (To.Absent) {
    return;
  }
  if (To.Ty->isPointerTy()) {
    Stored = B.CreateIntToPtr(Stored, To.Ty);
  } else if (To.Ty != Stored->getType()) {
    Stored = B.CreateBitCast(Stored, To.Ty);
  }
  B.CreateAlignedStore(Stored, To.Ptr, Align(1), To.Volatile);
  if (Base.K != Val::Frame || Mem.Mem.Index) {
    return;
  }
  // What the lifter knows of a frame slot is what the last store put there.
  int64_t Off = Base.Off + Mem.Mem.Imm + K * Mem.Acc.Bytes;
  dropIf(S.Slots, [&](auto &E) { return E.first < Off + (int64_t)Mem.Acc.Bytes && E.first + 8 > Off; });
  if (Mem.Acc.Bytes == 8 && !R.Fp && kind(R).K >= Val::Imm) {
    S.Slots[Off] = kind(R);
  }
}

void FunctionLifter::writeBack(const Memory &Mem, const Val &Base) {
  int64_t W = Mem.Mem.Writeback;
  unsigned N = Mem.Pair ? 2 : 1;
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
