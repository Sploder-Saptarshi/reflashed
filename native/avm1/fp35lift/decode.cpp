// Finds the code of a function: its blocks, and the jump tables they read.
#include "lift.h"

namespace {

// clang's -O0 switch, the one shape accepted: the index is compared, spilled, and reloaded for the table.
//   cmp xI, #N; str xI, [sp, #S]; b.hi default; adrp xT; add xT, xT, #lo; ldr xJ, [sp, #S];
//   ldrsw xE, [xT, xJ, lsl #2]; add xA, xT, xE; br xA
// The instructions before the br, in Dispatch; false: it is something else
constexpr unsigned DispatchLength = 8;

bool matchDispatch(const Decoder &Dec, const Code &C, const Insn &Br,
                   const Insn *(&Dispatch)[DispatchLength]) {
  static const char *const Shape[DispatchLength] = {"SUBSXri", "STRXui", "Bcc",      "ADRP",
                                                    "ADDXri",  "LDRXui", "LDRSWroX", "ADDXrs"};
  for (unsigned K = 0; K < DispatchLength; ++K) {
    auto Found = C.Insns.find(Br.Addr - 4 * (DispatchLength - K));
    if (Found == C.Insns.end() || Found->second.Op != Shape[K]) {
      return false;
    }
    Dispatch[K] = &Found->second;
  }
  const Insn *const *P = Dispatch;
  auto R = [&](unsigned K, unsigned N) { return Dec.reg(*P[K], N)->Idx; };
  return R(0, 0) == ZR && !P[0]->imm(3) && R(1, 0) == R(0, 1) && R(1, 1) == SP && P[2]->imm(0) == 8 &&
         R(4, 0) == R(3, 0) && R(4, 1) == R(3, 0) && !P[4]->imm(3) && R(5, 1) == SP &&
         P[5]->imm(2) == P[1]->imm(2) && R(6, 1) == R(3, 0) && R(6, 2) == R(5, 0) && !P[6]->imm(3) &&
         P[6]->imm(4) && R(7, 1) == R(3, 0) && R(7, 2) == R(6, 0) && !P[7]->imm(3) && R(0, 0) == ZR &&
         Dec.reg(Br, 0)->Idx == R(7, 0);
}

}  // namespace

// Whether the code goes on after the instruction: not after a call that a row makes a trap
bool Lift::comesBack(const Insn &In) {
  const std::string *Target = In.Op == "BL" ? Img.function(branchTarget(In)) : nullptr;
  if (In.Op == "BL" && !Target) {
    Target = Img.import(branchTarget(In));
  }
  Table::Match R = Target ? T.find("call", *Target) : Table::Match();
  return !(R && R.R->Value == "trap");
}

bool Lift::readJumpTable(const Insn &Br, Code &C) {
  const Insn *Dispatch[DispatchLength];
  if (!matchDispatch(Dec, C, Br, Dispatch)) {
    return false;
  }
  Code::Table &Tab = C.Tables[Br.Addr];
  const Insn &Compare = *Dispatch[0], &Page = *Dispatch[3], &Offset = *Dispatch[4];
  Tab.Base = (Page.Addr & ~0xFFFULL) + (Page.imm(1) << 12) + Offset.imm(2);
  unsigned Count = Compare.imm(2) + 1;
  StringRef Bytes = Img.bytes(Tab.Base, 4 * Count);
  for (unsigned I = 0; I < Count; ++I) {
    Tab.Entries.push_back(support::endian::read32le(Bytes.data() + 4 * I));
  }
  JumpTables[Tab.Base] = 4 * Count;
  return true;
}

// Decodes the code reachable from the entry of Name into C; false after reporting what stops it.
bool Lift::decode(StringRef Name, Code &C) {
  C.Name = Name.str();
  auto It = Img.Symbols.find(Name);
  if (It == Img.Symbols.end() || !Img.function(It->second)) {
    return error("no FP35 function " + Name), false;
  }
  C.Begin = It->second;
  C.End = Img.functionEnd(C.Begin);
  unsigned Before = Errors;
  std::set<uint64_t> Leaders{C.Begin};
  std::vector<uint64_t> Work{C.Begin};
  auto Reach = [&](uint64_t A, bool Leader) {
    if (A < C.Begin || A >= C.End) {
      return error(Name + ": branch to " + hex(A) + ", outside the function");
    }
    if (Leader) {
      Leaders.insert(A);
    }
    if (!C.Insns.count(A)) {
      Work.push_back(A);
    }
  };
  while (!Work.empty()) {
    uint64_t A = Work.back();
    Work.pop_back();
    if (C.Insns.count(A)) {
      continue;
    }
    std::optional<Insn> Decoded = Dec.decode(Img, A);
    if (!Decoded) {
      return error(Name + ": cannot decode the instruction at " + hex(A)), false;
    }
    const Insn &In = C.Insns.emplace(A, *Decoded).first->second;
    if (In.Op == "RET" || !comesBack(In)) {
      continue;
    }
    if (In.Op == "B") {
      Reach(branchTarget(In), true);
    } else if (isBranch(In.Op)) {
      Reach(branchTarget(In), true), Reach(A + 4, true);
    } else if (In.Op != "BR") {
      Work.push_back(A + 4);
    } else if (readJumpTable(In, C)) {
      for (int32_t Entry : C.Tables[A].Entries) {
        Reach(C.Tables[A].Base + Entry, true);
      }
    } else {
      return error(Name + ": indirect branch at " + hex(A) + " is not a recognised jump table"), false;
    }
  }
  checkDispatchEntries(Name, C, Leaders);
  findSuccessors(C, Leaders);
  return Errors == Before;
}

// The index a table reads is the one compared only if nothing else enters between the compare and the branch
void Lift::checkDispatchEntries(StringRef Name, const Code &C, const std::set<uint64_t> &Leaders) {
  for (auto &[A, Tab] : C.Tables) {
    for (uint64_t P = A - 28; P <= A; P += 4) {
      if (P != A - 20 && Leaders.count(P)) {
        error(Name + ": a branch enters the jump table dispatch at " + hex(P));
      }
    }
  }
}

// The blocks: from each leader to the next branch or leader
void Lift::findSuccessors(Code &C, const std::set<uint64_t> &Leaders) {
  for (auto I = C.Insns.begin(); I != C.Insns.end(); ++I) {
    if (!Leaders.count(I->first)) {
      continue;
    }
    auto J = I;
    while (true) {
      StringRef Op = J->second.Op;
      if (Op == "RET" || Op == "BR" || isBranch(Op) || !comesBack(J->second)) {
        break;
      }
      auto N = std::next(J);
      if (N == C.Insns.end() || N->first != J->first + 4 || Leaders.count(N->first)) {
        break;
      }
      J = N;
    }
    std::vector<uint64_t> &S = C.Blocks[I->first];
    const Insn &Last = J->second;
    if (Last.Op == "B") {
      S = {(uint64_t)branchTarget(Last)};
    } else if (isBranch(Last.Op)) {
      S = {(uint64_t)branchTarget(Last), Last.Addr + 4};
    } else if (Last.Op == "BR") {
      for (int32_t E : C.Tables[Last.Addr].Entries) {
        S.push_back(C.Tables[Last.Addr].Base + E);
      }
    } else if (Last.Op != "RET" && comesBack(Last)) {
      S = {Last.Addr + 4};
    }
  }
}
