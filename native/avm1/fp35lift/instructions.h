// arm64 instructions: their decoder, and what they do to memory and control flow.
#pragma once

#include "support.h"
#include "llvm/MC/MCAsmInfo.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCDisassembler/MCDisassembler.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/TargetSelect.h"
#include <optional>

// A register operand. General: Idx 0..30 are x0..x30, 31 is sp, 32 the zero register; Bits is 64 for x, 32
// for w. Floating point: Idx 0..31 with Bits 64 for d, 32 for s.
struct Reg {
  unsigned Idx = 32;
  unsigned Bits = 64;
  bool Fp = false;
};

inline constexpr unsigned SP = 31, ZR = 32, LR = 30;

// One decoded arm64 instruction: Op is LLVM's opcode name, such as LDRXui.
struct Insn {
  uint64_t Addr;
  StringRef Op;
  MCInst I;

  int64_t imm(unsigned N) const { return I.getOperand(N).getImm(); }
};

class Decoder {
  Triple TT{"arm64-apple-macosx"};
  std::unique_ptr<MCRegisterInfo> MRI;
  std::unique_ptr<MCAsmInfo> MAI;
  std::unique_ptr<MCSubtargetInfo> STI;
  std::unique_ptr<MCInstrInfo> MII;
  std::unique_ptr<MCContext> Ctx;
  std::unique_ptr<MCDisassembler> Dis;
  std::map<unsigned, Reg> Regs;

public:
  Decoder() {
    LLVMInitializeAArch64TargetInfo();
    LLVMInitializeAArch64TargetMC();
    LLVMInitializeAArch64Disassembler();
    std::string Err;
    const Target *T = TargetRegistry::lookupTarget(TT.str(), Err);
    if (!T) {
      die(Err);
    }
    MRI.reset(T->createMCRegInfo(TT.str()));
    MAI.reset(T->createMCAsmInfo(*MRI, TT.str(), MCTargetOptions()));
    STI.reset(T->createMCSubtargetInfo(TT.str(), "", ""));
    MII.reset(T->createMCInstrInfo());
    Ctx = std::make_unique<MCContext>(TT, MAI.get(), MRI.get(), STI.get());
    Dis.reset(T->createMCDisassembler(*STI, *Ctx));
    for (unsigned R = 1; R < MRI->getNumRegs(); ++R) {
      StringRef N = MRI->getName(R);
      unsigned I;
      if (N == "FP" || N == "LR") {
        Regs[R] = {N == "FP" ? 29u : LR, 64};
      } else if (N == "SP" || N == "WSP") {
        Regs[R] = {SP, N == "SP" ? 64u : 32u};
      } else if (N == "XZR" || N == "WZR") {
        Regs[R] = {ZR, N == "XZR" ? 64u : 32u};
      } else if (N.size() < 2 || N.drop_front().getAsInteger(10, I) || I > 31) {
        continue;
      } else if ((N[0] == 'X' || N[0] == 'W') && I < 31) {
        Regs[R] = {I, N[0] == 'X' ? 64u : 32u};
      } else if (N[0] == 'D' || N[0] == 'S') {
        Regs[R] = {I, N[0] == 'D' ? 64u : 32u, true};
      }
    }
  }

  std::optional<Insn> decode(const Image &Img, uint64_t A) const {
    Insn In{A, "", {}};
    uint64_t Size;
    StringRef B = Img.bytes(A, 4);
    if (Dis->getInstruction(In.I, Size, ArrayRef<uint8_t>(B.bytes_begin(), 4), A, nulls()) !=
        MCDisassembler::Success) {
      return std::nullopt;
    }
    In.Op = MII->getName(In.I.getOpcode());
    return In;
  }

  std::optional<Reg> reg(const Insn &In, unsigned N) const {
    const MCOperand &O = In.I.getOperand(N);
    if (!O.isReg()) {
      return std::nullopt;
    }
    auto It = Regs.find(O.getReg());
    if (It == Regs.end()) {
      return std::nullopt;
    }
    return It->second;
  }

  std::string text(const Insn &In) const {
    std::string S = hex(In.Addr) + " " + In.Op.str();
    for (const MCOperand &O : In.I) {
      S += O.isReg()   ? " " + std::string(MRI->getName(O.getReg()))
           : O.isImm() ? " #" + std::to_string(O.getImm())
                       : " ?";
    }
    return S;
  }
};

// A memory operand: the base register plus Imm, or plus an index register scaled by 1 << IndexShift; after
// the access the base register grows by Writeback.
struct MemOperand {
  Reg Base;
  int64_t Imm = 0, Writeback = 0;
  std::optional<Reg> Index;
  unsigned IndexShift = 0, Extend = 0;  // Extend: 0 none, 1 uxtw, 2 sxtw
};

// The size and kind of each load and store, by the middle of its opcode name.
struct Access {
  unsigned Bytes;
  bool Signed;
};

inline const std::map<StringRef, Access> Accesses = {
    {"X", {8, false}},  {"W", {4, false}},  {"BB", {1, false}}, {"HH", {2, false}},
    {"SW", {4, true}},  {"SBW", {1, true}}, {"SBX", {1, true}}, {"SHW", {2, true}},
    {"SHX", {2, true}}, {"D", {8, false}},  {"S", {4, false}}};

struct Memory {
  bool Load, Pair;
  Access Acc;
  MemOperand Mem;
  unsigned First;  // operand number of the first data register
};

inline std::optional<Memory> memory(const Decoder &Dec, const Insn &In) {
  StringRef Op = In.Op;
  Memory R{};
  bool Unscaled = Op.consume_front("LDUR") || Op.consume_front("STUR");
  if (Unscaled) {
    R.Load = In.Op.starts_with("LD");
  } else if (Op.consume_front("LDP") || Op.consume_front("STP")) {
    R.Load = In.Op.starts_with("LD"), R.Pair = true;
  } else if (Op.consume_front("LDR") || Op.consume_front("STR")) {
    R.Load = In.Op.starts_with("LD");
  } else {
    return std::nullopt;
  }
  StringRef Mode = Unscaled                         ? (Op.consume_back("i") ? "i" : "?")
                   : Op.consume_back("ui")          ? "ui"
                   : Op.consume_back("roX")         ? "roX"
                   : Op.consume_back("roW")         ? "roW"
                   : Op.consume_back("pre")         ? "pre"
                   : Op.consume_back("post")        ? "post"
                   : R.Pair && Op.consume_back("i") ? "i"
                                                    : "?";
  auto It = Accesses.find(Op);
  if (Mode == "?" || It == Accesses.end() || (R.Pair && Mode.starts_with("ro"))) {
    return std::nullopt;
  }
  R.Acc = It->second;
  bool Wb = Mode == "pre" || Mode == "post";
  R.First = Wb ? 1 : 0;
  unsigned BaseOp = R.First + (R.Pair ? 2 : 1);
  auto Base = Dec.reg(In, BaseOp);
  if (!Base) {
    return std::nullopt;
  }
  R.Mem.Base = *Base;
  if (Mode.starts_with("ro")) {
    R.Mem.Index = Dec.reg(In, BaseOp + 1);
    R.Mem.Extend = Mode == "roW" ? (In.imm(BaseOp + 2) ? 2 : 1) : (In.imm(BaseOp + 2) ? 3 : 0);
    if (R.Mem.Extend == 3) {
      return std::nullopt;  // sxtx of an x register: never emitted by clang
    }
    R.Mem.IndexShift = In.imm(BaseOp + 3) ? countr_zero(R.Acc.Bytes) : 0;
  } else {
    int64_t Imm = In.imm(BaseOp + 1);
    if (Mode == "ui" || (R.Pair && Mode == "i") || (R.Pair && Wb)) {
      Imm *= R.Acc.Bytes;
    }
    R.Mem.Imm = Mode == "post" ? 0 : Imm;
    R.Mem.Writeback = Wb ? Imm : 0;
  }
  return R;
}

inline uint64_t logicalImmediate(uint64_t Enc, unsigned Bits) {
  unsigned N = Enc >> 12 & 1, Immr = Enc >> 6 & 63, Imms = Enc & 63;
  unsigned Len = 31 - countl_zero((N << 6) | (~Imms & 63));
  unsigned Size = 1u << Len, R = Immr & (Size - 1), S = Imms & (Size - 1);
  uint64_t Pattern = S + 1 == 64 ? ~0ULL : (1ULL << (S + 1)) - 1;
  if (R) {
    Pattern = (Pattern >> R | Pattern << (Size - R)) & (Size == 64 ? ~0ULL : (1ULL << Size) - 1);
  }
  for (; Size < Bits; Size *= 2) {
    Pattern |= Pattern << Size;
  }
  return Bits == 64 ? Pattern : Pattern & 0xFFFFFFFF;
}

inline bool isBranch(StringRef Op) {
  return Op == "B" || Op == "Bcc" || Op.starts_with("CBZ") || Op.starts_with("CBNZ") ||
         Op.starts_with("TBZ") || Op.starts_with("TBNZ");
}

inline int64_t branchTarget(const Insn &In) {
  return In.Addr + 4 * In.imm(In.I.getNumOperands() - 1);
}
