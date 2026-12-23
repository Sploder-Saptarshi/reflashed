#include "lift.h"
#include "llvm/IR/PatternMatch.h"

using namespace llvm::PatternMatch;

// Resolves every field and sizeof row to an armv7 type and path, and checks it against its two witnesses.
void Lift::resolveRows() {
  for (StringRef Kind : {"field", "sizeof"}) {
    for (auto &[Name, R] : T.kind(Kind)) {
      StringRef AirWitness = StringRef(R.Witness).split(' ').second;
      // `~` after the AIR witness: it uses the type, but no AIR function reads this member.
      bool TypeOnly = AirWitness.consume_back("~");
      if (Kind == "field") {
        auto [Type, OffText] = StringRef(Name).rsplit('+');
        uint64_t Off;
        if (!OffText.consume_front("0x") || OffText.getAsInteger(16, Off) || fieldKey(Type, Off) != Name) {
          die(R.Where + ": write the key as <FP35 type>+0x<four hex digits>");
        }
        if (bool Base = StringRef(R.Value).starts_with("base:"); Base || R.Value == "absent") {
          if (R.Armv7 != "-" || AirWitness != "-") {
            die(R.Where + ": an absent field and a base class have no armv7 type and no AIR witness");
          }
          if (Base && Off) {
            die(R.Where + ": a base class is at offset 0");
          }
          Fields[Name] = {nullptr, {}, nullptr, R.Value};
          continue;
        }
      }
      StringRef Struct = R.Armv7, PathText;
      if (Kind == "field") {
        std::tie(Struct, PathText) = Struct.rsplit(':');
      }
      SmallVector<unsigned, 4> Path;
      SmallVector<StringRef, 4> Steps;
      if (Kind == "field") {
        PathText.split(Steps, '.');
      }
      for (StringRef Step : Steps) {
        if (Step.getAsInteger(10, Path.emplace_back())) {
          die(R.Where + ": bad path " + PathText);
        }
      }
      auto Named = [&](Type *Ty) { return isa<StructType>(Ty) && sameName(cast<StructType>(Ty), Struct); };
      const Instruction *I = A.find(AirWitness, [&](const Instruction &I) {
        auto *G = dyn_cast<GetElementPtrInst>(&I);
        if (Kind == "sizeof") {
          return G ? Named(G->getSourceElementType()) && !isa<ConstantInt>(G->getOperand(1))
                   : isa<AllocaInst>(I) && Named(cast<AllocaInst>(I).getAllocatedType());
        }
        if (!G || !Named(G->getSourceElementType())) {
          return false;
        }
        bool Same = G->getNumIndices() == Path.size() + 1 && match(G->getOperand(1), m_Zero());
        for (unsigned K = 0; Same && K < Path.size(); ++K) {
          Same = match(G->getOperand(K + 2), m_SpecificInt(Path[K]));
        }
        return Same != TypeOnly;
      });
      if (!I) {
        die(R.Where + ": AIR witness " + AirWitness + " has no " +
            (Kind == "sizeof" ? "getelementptr that indexes " + Struct + " and no alloca of it"
             : TypeOnly       ? "getelementptr on " + Struct + " other than to that member"
                              : "getelementptr on " + R.Armv7));
      }
      if (Kind == "sizeof") {
        uint64_t Size;
        if (StringRef(R.Value).getAsInteger(10, Size) || !Size) {
          die(R.Where + ": bad size " + R.Value);
        }
        auto *G = dyn_cast<GetElementPtrInst>(I);
        Elements[Name] = {
            cast<StructType>(G ? G->getSourceElementType() : cast<AllocaInst>(I)->getAllocatedType()), Size};
        continue;
      }
      auto *ST = cast<StructType>(cast<GetElementPtrInst>(I)->getSourceElementType());
      SmallVector<uint64_t, 5> Indices{0};
      Indices.append(Path.begin(), Path.end());
      Type *Leaf = GetElementPtrInst::getIndexedType(ST, Indices);
      StringRef V = R.Value;
      if (V != "-" && V != "word" && !V.starts_with("ptr:") && !V.starts_with("obj:")) {
        die(R.Where + ": bad value " + R.Value);
      }
      if (!Leaf) {
        die(R.Where + ": " + R.Armv7 + " is no member");
      }
      // A member that wraps one scalar, as a GCMember wraps a pointer, is that scalar.
      const DataLayout &DL = M.getDataLayout();
      for (uint64_t Size = DL.getTypeAllocSize(Leaf); !V.starts_with("obj:") && Leaf->isAggregateType();) {
        Leaf = Leaf->isStructTy() && Leaf->getStructNumElements() ? Leaf->getStructElementType(0)
               : Leaf->isArrayTy()                                ? Leaf->getArrayElementType()
                                                                  : nullptr;
        if (!Leaf || DL.getTypeAllocSize(Leaf) != Size) {
          die(R.Where + ": " + R.Armv7 + " is not one scalar");
        }
      }
      if (Leaf->isAggregateType() != V.starts_with("obj:")) {
        die(R.Where + ": " + R.Armv7 + " is no member object");
      }
      Fields[Name] = {ST, Path, Leaf, R.Value};
    }
  }

  // The FP35 half: the witness, typed as a lifted function is, touches what the row describes.
  for (auto &[Type, R] : T.kind("vtable")) {
    if (!facts(R.Witness).Fields.count(Type)) {
      die(R.Where + ": FP35 witness " + R.Witness + " does not read the vtable pointer of " + Type);
    }
  }
  for (StringRef Kind : {"field", "sizeof"}) {
    for (auto &Entry : T.kind(Kind)) {
      const std::string &Name = Entry.first;
      const Row &R = Entry.second;
      StringRef Fp35 = StringRef(R.Witness).split(' ').first;
      const Facts &Seen = facts(Fp35);
      std::string Star;
      if (Kind == "field") {
        if (none_of(Seen.Fields, [&](const std::string &Key) { return glob(Name, Key, Star); })) {
          die(R.Where + ": FP35 witness " + Fp35 + " does not access " + Name);
        }
        continue;
      }
      uint64_t Size = Elements.at(Name).Size;
      bool Shown = any_of(Seen.Scales,
                          [&](auto &Scale) { return glob(Name, Scale.first, Star) && Scale.second == Size; });
      // One in its frame, with the next thing the function keeps there at most 8 bytes of padding beyond its
      // size.
      for (auto &[Off, Type] : Seen.Objects) {
        if (Shown || !glob(Name, Type, Star)) {
          continue;
        }
        auto Next = Seen.Touched.upper_bound(Off);
        while (Next != Seen.Touched.end() && T.find("field", fieldKey(Type, *Next - Off))) {
          ++Next;
        }
        Shown = Next != Seen.Touched.end() && (uint64_t)(*Next - Off) >= Size &&
                (uint64_t)(*Next - Off) < Size + 8;
      }
      if (!Shown) {
        die(R.Where + ": FP35 witness " + Fp35 + " neither scales an index into " + Name + " by " + R.Value +
            " nor keeps one of that size in its frame");
      }
    }
  }
}
