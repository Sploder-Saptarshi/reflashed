#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/AsmParser/Parser.h"
#include "llvm/Bitcode/BitcodeReader.h"
#include "llvm/Bitcode/BitcodeWriter.h"
#include "llvm/Demangle/Demangle.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/PatternMatch.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Linker/IRMover.h"
#include "llvm/MC/MCAsmInfo.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCDisassembler/MCDisassembler.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Object/MachO.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/FormatVariadic.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/raw_ostream.h"
#include <map>
#include <set>
using namespace llvm;
using namespace llvm::PatternMatch;

static const char Usage[] =
    R"(fp35lift: functions of the Flash Player 35 macOS arm64 build as armv7-form bitcode.

  fp35lift <macho> <bcdir> <out.bc> <table.tsv>... [--prefix <text>] [--control <opcode>]

Lifts every function a `lift` row names into one module in the form of the
armv7 members in <bcdir>, for `airfix fix`, and prints the arm64 opcodes it
lifted. A lifted function is named <prefix><name>; without a prefix it may
have the name of an AIR function only to replace a strong one, as an
`override` row of data/abi.tsv lets it. Anything the tables do not
cover fails the run, which lists every problem. --control lifts one opcode
wrongly, a seeded wrong rule that a test must reject: an integer it writes or
stores is off by one, a floating-point value it writes or stores has the other
sign, Z is inverted in the flags it sets, and Bcc takes LE as LT.

The frame of a lifted function is memory: every access to it is volatile, so
a callee that holds its address and MMgc's conservative stack scan see what
lifted code keeps there. Registers are not memory, so the run proves that no
register and no flag is read after a call before it is written: only the
frame carries a value across a call. x19-x28 and d8-d15 may only be saved and
restored.

Tables are tab separated `kind key armv7 value witness note`, sorted by kind
then key; the rows of all tables merge. A `*` in a key stands for any text,
and a `*` in the value of that row for the text it stood for.
  lift    key is an FP35 function; one with a `*` lifts each function it matches
          that lifted code calls. value is - for the type of the AIR function
          of that name, or its type as FP35 passes its arguments: an LLVM
          function type, in which `ptr sret` is the result pointer in x8.
          armv7 is - or, where the armv7 function has an i32 for an i64 of
          value (a long), the armv7 type.
  call    key is an FP35 function that lifted code calls. value is trap (it
          does not return: a failed FP35 debug assert), nop, zero (a nop
          that answers 0 or null), probe (the stack probe, which keeps every
          register), or types as in a lift row: the call goes to the function
          of that name that AIR, src/, libc or a test defines. A number after
          a parameter's type, as in `i64 24`, is the one constant that lifted
          code may pass for it. A callee without a lift or call row is the
          AIR function of its name. A mangled name is checked against the
          type, and a typed pointer against the parameter it is passed for.
  result  key is an FP35 function, value the FP35 type that its pointer result,
          or the pointer it takes in x8, points to. An i32 result with such a
          row is a one-pointer object returned by value.
  data    key is a variable FP35 imports. value is word: its 8 bytes are the 4
          of the variable of that name here.
  field   key is <FP35 type>+0x<offset>. armv7 is <struct type>:<path>, path as
          in `airfix layout`. value is - for the same width, word for an 8-byte
          FP35 integer kept in 4 armv7 bytes, ptr:<FP35 type> for a pointer,
          obj:<FP35 type> for a member object, whose address lifted code may
          take and which at offset 0 is a base class. With armv7 - it is
          base:<FP35 type> at offset 0, a base class that no AIR code names:
          the object is one of that type at the same address; or absent when
          AIR has no such member: loads read 0 and stores are dropped.
  vtable  key is an FP35 type whose first word points to a vtable. armv7 is
          <member>:<vtable>, the vtable that names the type's virtual functions
          in both builds: a virtual call goes to the slot AIR has the FP35
          function's name in.
  sizeof  key is an FP35 type, armv7 its struct type, value its FP35 size: the
          scale of an index register, and the room of one in a frame, which
          the armv7 type must fit.
  The witness of a field or sizeof row is `<FP35 function> <member>:<AIR
  function>`. The FP35 function must access that offset of that type, as the
  typing of its registers shows (or scale an index into the type by that
  size, or keep one of that size in its frame), and the AIR function must
  have a getelementptr on that type and path (or one that indexes the type,
  or an alloca of it). A `~` after the AIR function says that no AIR code
  reads the member, as only the code AIR lacks does: the function then has a
  getelementptr on the type and none on the path. A row with armv7 - has no
  AIR half, and a vtable row is witnessed by an FP35 function alone.
)";

static std::string Control;
static unsigned Errors;

[[noreturn]] static void die(const Twine &Msg) {
  errs() << "fp35lift: " << Msg << "\n";
  exit(1);
}

template <class T> static T check(Expected<T> E, const Twine &What) {
  if (!E) {
    die(What + ": " + toString(E.takeError()));
  }
  return std::move(*E);
}

static std::string hex(uint64_t V) {
  return "0x" + utohexstr(V, /*LowerCase=*/true);
}

// The key of a field row: four hex digits, so that a table sorted by key is sorted by offset.
static std::string fieldKey(StringRef Type, int64_t Off) {
  return (Type + "+" + formatv("{0:x4}", Off)).str();
}

template <class Map, class Pred> static void dropIf(Map &M, Pred P) {
  for (auto It = M.begin(); It != M.end();) {
    It = P(*It) ? M.erase(It) : std::next(It);
  }
}

// Whether Text matches Pattern, in which one `*` stands for any text; Star receives that text.
static bool glob(StringRef Pattern, StringRef Text, std::string &Star) {
  if (!Pattern.contains('*')) {
    return Pattern == Text;
  }
  auto [Head, Tail] = Pattern.split('*');
  if (Text.size() < Head.size() + Tail.size() || !Text.starts_with(Head) || !Text.ends_with(Tail)) {
    return false;
  }
  Star = Text.slice(Head.size(), Text.size() - Tail.size()).str();
  return true;
}

// The FP35 binary: sections, symbols, and the import behind each stub and GOT entry.
class Image {
  object::OwningBinary<object::Binary> Bin;
  std::map<uint64_t, std::string> Text, Data, Imports;

public:
  struct Section {
    uint64_t Addr;
    std::string Segment, Name;
    StringRef Bytes;
  };

  std::vector<Section> Sections;
  StringMap<uint64_t> Symbols;

  explicit Image(StringRef Path) : Bin(check(object::createBinary(Path), Path)) {
    auto *M = dyn_cast<object::MachOObjectFile>(Bin.getBinary());
    if (!M || M->getArch() != Triple::aarch64) {
      die(Path + ": not an arm64 Mach-O");
    }
    for (const object::SectionRef &S : M->sections()) {
      auto H = M->getSection64(S.getRawDataRefImpl());
      Section Sec{H.addr, std::string(H.segname, strnlen(H.segname, 16)),
                  std::string(H.sectname, strnlen(H.sectname, 16)), ""};
      if (!S.isBSS()) {
        Sec.Bytes = check(S.getContents(), "section");
      }
      unsigned Entry = Sec.Name == "__stubs" ? H.reserved2 : Sec.Name == "__got" ? 8 : 0;
      for (uint32_t I = 0; Entry && I < H.size / Entry; ++I) {
        uint32_t Sym = M->getIndirectSymbolTableEntry(M->getDysymtabLoadCommand(), H.reserved1 + I);
        if (!(Sym & (MachO::INDIRECT_SYMBOL_LOCAL | MachO::INDIRECT_SYMBOL_ABS))) {
          Imports[H.addr + I * Entry] =
              check(M->getSymbolByIndex(Sym)->getName(), "import").drop_front().str();
        }
      }
      Sections.push_back(Sec);
    }
    for (const object::SymbolRef &S : M->symbols()) {
      auto Sec = check(S.getSection(), "symbol");
      StringRef Name = check(S.getName(), "symbol");
      if (Sec == M->section_end() || Name.empty() ||
          (check(S.getFlags(), "symbol") & object::SymbolRef::SF_FormatSpecific)) {
        continue;
      }
      uint64_t A = check(S.getAddress(), "symbol");
      (check(Sec->getName(), "section") == "__text" ? Text : Data)[A] = Name.drop_front().str();
      Symbols[Name.drop_front()] = A;
    }
  }

  const Section *section(uint64_t A) const {
    for (const Section &S : Sections) {
      if (A >= S.Addr && A - S.Addr < S.Bytes.size()) {
        return &S;
      }
    }
    return nullptr;
  }

  // [begin, end) of the function at A: up to the next symbol in __text.
  uint64_t functionEnd(uint64_t A) const {
    auto It = Text.upper_bound(A);
    return It == Text.end() ? section(A)->Addr + section(A)->Bytes.size() : It->first;
  }

  const std::string *function(uint64_t A) const {
    auto It = Text.find(A);
    return It == Text.end() ? nullptr : &It->second;
  }

  // The symbol a stub at A jumps to or a GOT entry at A holds the address of.
  const std::string *import(uint64_t A) const {
    auto It = Imports.find(A);
    return It == Imports.end() ? nullptr : &It->second;
  }

  // The read-only object holding A, which a lifted module may copy: [begin, end), or {0, 0}.
  std::pair<uint64_t, uint64_t> constant(uint64_t A) const {
    const Section *S = section(A);
    if (!S || S->Segment != "__TEXT" || S->Name == "__text" || S->Name == "__stubs") {
      return {0, 0};
    }
    uint64_t End = S->Addr + S->Bytes.size();
    if (S->Name == "__cstring") {
      return {A, A + S->Bytes.drop_front(A - S->Addr).find('\0') + 1};
    }
    auto It = Data.upper_bound(A);
    if (It == Data.begin() || section(std::prev(It)->first) != S) {
      return {0, 0};
    }
    return {std::prev(It)->first, It != Data.end() ? std::min(It->first, End) : End};
  }

  bool isString(uint64_t A) const { return section(A) && section(A)->Name == "__cstring"; }

  StringRef bytes(uint64_t A, uint64_t N) const {
    const Section *S = section(A);
    if (!S || A - S->Addr + N > S->Bytes.size()) {
      die("no bytes at " + hex(A));
    }
    return S->Bytes.substr(A - S->Addr, N);
  }
};

// A register operand. General: Idx 0..30 are x0..x30, 31 is sp, 32 the zero register; Bits is 64 for x, 32
// for w. Floating point: Idx 0..31 with Bits 64 for d, 32 for s.
struct Reg {
  unsigned Idx = 32;
  unsigned Bits = 64;
  bool Fp = false;
};

static constexpr unsigned SP = 31, ZR = 32, LR = 30;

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

// What the lifter knows of the 64-bit value in a register or 8-byte frame slot. The order is that of the
// first four kinds: each knows less than the next.
struct Val {
  enum Kind : uint8_t {
    Dead,  // nothing: undefined at entry, or left by a call
    Low,  // its low 32 bits are defined: a 32-bit argument or result
    Word,  // a 32-bit value, zero-extended
    Any,  // a 64-bit value
    Imm,  // the integer Off
    Page,  // the page Off that adrp names; it has no run-time value
    // the function or variable Type by name alone: an import read from the GOT, or a function that a
    // row turns into nothing; it has no run-time value
    Import,
    Data,  // the FP35 address Off, inside read-only bytes that the module copies
    Frame,  // the address Off bytes from the sp at entry
    Obj,  // a pointer to the FP35 type Type
    VTable,  // the vtable pointer of an object of the FP35 type Type
    Func,  // the address of the FP35 function Type, read from a vtable
  } K = Dead;

  int64_t Off = 0;
  std::string Type;

  bool operator==(const Val &O) const { return K == O.K && Off == O.Off && Type == O.Type; }

  bool wide() const { return K != Dead && K != Low && K != Word; }
};

static Val obj(StringRef T) {
  return T == "void" ? Val{Val::Any} : Val{Val::Obj, 0, T.str()};
}

struct State {
  std::array<Val, 32> X;
  uint32_t Fp = 0;  // the floating-point registers that hold a value
  bool Flags = false;  // NZCV hold a comparison
  std::map<int64_t, Val> Slots;  // 8-byte frame slots whose content is more than a number

  bool operator==(const State &O) const {
    return X == O.X && Fp == O.Fp && Flags == O.Flags && Slots == O.Slots;
  }

  void join(const State &O) {
    for (unsigned I = 0; I < X.size(); ++I) {
      if (!(X[I] == O.X[I])) {
        bool Valueless = X[I].K == Val::Page || X[I].K == Val::Import || O.X[I].K == Val::Page ||
                         O.X[I].K == Val::Import;
        Val::Kind Least = std::min(X[I].K, O.X[I].K);
        X[I] = {Valueless ? Val::Dead : Least <= Val::Low ? Least : Val::Any};
      }
    }
    Fp &= O.Fp;
    Flags &= O.Flags;
    dropIf(Slots, [&](auto &E) { return !O.Slots.count(E.first) || !(O.Slots.at(E.first) == E.second); });
  }
};

// The size of a C scalar that is the same in both builds, or 0.
static unsigned scalar(StringRef T) {
  return StringSwitch<unsigned>(T)
      .Cases("bool", "char", "signed char", "unsigned char", 1)
      .Cases("short", "unsigned short", "char16_t", 2)
      .Cases("int", "unsigned int", "float", "wchar_t", 4)
      .Cases("long long", "unsigned long long", "double", 8)
      .Default(0);
}

// An FP35 type of 8 bytes that takes 4 here: a pointer or a long.
static bool word(StringRef T) {
  return T.ends_with("*") || T == "long" || T == "unsigned long";
}

// What a mangled name says of a function: its class, and its parameter types with `&` and const dropped.
struct Mangled {
  bool Known = false, Variadic = false;
  std::string Class;
  std::vector<std::string> Params;
};

static Mangled mangled(StringRef Name) {
  Mangled M;
  ItaniumPartialDemangler D;
  std::string Kept = Name.str();  // the demangler points into it
  if (D.partialDemangle(Kept.c_str()) || !D.isFunction()) {
    return M;
  }
  M.Known = true;
  auto Text = [](char *S) {
    std::string R = S ? S : "";
    free(S);
    return R;
  };
  M.Class = Text(D.getFunctionDeclContextName(nullptr, nullptr));
  std::string List = Text(D.getFunctionParameters(nullptr, nullptr));
  StringRef L = StringRef(List).drop_front().drop_back();
  for (size_t Depth = 0, Start = 0, I = 0; I <= L.size(); ++I) {
    if (I < L.size() && (L[I] == '<' || L[I] == '(')) {
      ++Depth;
    }
    if (I < L.size() && (L[I] == '>' || L[I] == ')')) {
      --Depth;
    }
    if (I != L.size() && (L[I] != ',' || Depth)) {
      continue;
    }
    std::string T = L.slice(Start, I).trim().str();
    Start = I + 1;
    for (StringRef Qualifier : {" const", "const "}) {
      for (size_t At; (At = T.find(Qualifier)) != std::string::npos;) {
        T.erase(At, Qualifier.size());
      }
    }
    if (T == "...") {
      M.Variadic = true;
    } else if (StringRef(T).contains('(')) {
      M.Params.push_back("void*");
    } else if (!T.empty()) {
      M.Params.push_back(T.back() == '&' ? T.substr(0, T.size() - 1) + "*" : T);
    }
  }
  return M;
}

// One row of a table.
struct Row {
  std::string Armv7, Value, Witness, Where;
};

class Table {
  std::map<std::string, std::map<std::string, Row>> Rows;

public:
  struct Match {
    const std::string *Key = nullptr;
    const Row *R = nullptr;
    std::string Star;

    explicit operator bool() const { return R; }

    std::string value() const {
      std::string V = R->Value;
      if (size_t At = V.find('*'); At != std::string::npos) {
        V.replace(At, 1, Star);
      }
      return V;
    }
  };

  void load(StringRef Path) {
    auto Buf = MemoryBuffer::getFile(Path);
    if (!Buf) {
      die(Path + ": " + Buf.getError().message());
    }
    SmallVector<StringRef, 0> Lines;
    (*Buf)->getBuffer().split(Lines, '\n', -1, /*KeepEmpty=*/false);
    std::pair<std::string, std::string> Prev;
    for (StringRef Line : Lines) {
      if (Line.starts_with("#")) {
        continue;
      }
      SmallVector<StringRef, 6> F;
      Line.split(F, '\t');
      static const std::set<StringRef> Kinds = {"call",   "data", "field",  "lift",
                                                "result", "site", "sizeof", "vtable"};
      if (F.size() != 6 || !Kinds.count(F[0]) || F[1].empty()) {
        die(Path + ": bad row: " + Line);
      }
      std::pair Key(F[0].str(), F[1].str());
      if (Key <= Prev) {
        die(Path + ": row out of order: " + Line);
      }
      Prev = Key;
      if (!Rows[Key.first]
               .try_emplace(Key.second, Row{F[2].str(), F[3].str(), F[4].str(), (Path + ": " + F[1]).str()})
               .second) {
        die(Path + ": row repeats another table's: " + Line);
      }
    }
  }

  const std::map<std::string, Row> &kind(StringRef Kind) const {
    static const std::map<std::string, Row> None;
    auto It = Rows.find(Kind.str());
    return It == Rows.end() ? None : It->second;
  }

  // The row of a kind with this key, or else the one row whose key matches it.
  Match find(StringRef Kind, StringRef Key) const {
    auto &K = kind(Kind);
    if (auto It = K.find(Key.str()); It != K.end()) {
      return {&It->first, &It->second, ""};
    }
    Match M;
    for (auto &[Pattern, R] : K) {
      std::string Star;
      if (!StringRef(Pattern).contains('*') || !glob(Pattern, Key, Star)) {
        continue;
      }
      if (M) {
        die(Key + " matches two " + Kind + " rows: " + *M.Key + " and " + Pattern);
      }
      M = {&Pattern, &R, Star};
    }
    return M;
  }
};

// What a field row resolves to.
struct Field {
  StructType *Struct = nullptr;
  SmallVector<unsigned, 4> Path;
  Type *Leaf = nullptr;
  std::string Value;
};

// The armv7 members, lazily loaded into one context: function types by name, witnesses, and vtables.
class Air {
  std::vector<std::unique_ptr<MemoryBuffer>> Buffers;
  StringMap<Module *> Members;
  StringMap<MemoryBufferRef> Bitcode;  // by module identifier

public:
  std::vector<std::unique_ptr<Module>> Modules;
  StringMap<Function *> Defined;

  Air(LLVMContext &Ctx, StringRef Dir) {
    std::error_code EC;
    std::vector<std::string> Paths;
    for (sys::fs::directory_iterator It(Dir, EC), End; It != End && !EC; It.increment(EC)) {
      if (StringRef(It->path()).ends_with(".bc")) {
        Paths.push_back(It->path());
      }
    }
    // In name order, not the order the file system lists them in: Defined keeps the first member's copy of an
    // inline function, and the first member gives the lifted module its target triple.
    sort(Paths);
    for (StringRef Path : Paths) {
      auto Buf = MemoryBuffer::getFile(Path);
      if (!Buf) {
        die(Path + ": " + Buf.getError().message());
      }
      Buffers.push_back(std::move(*Buf));
      Bitcode[Path] = Buffers.back()->getMemBufferRef();
      Modules.push_back(check(getLazyBitcodeModule(Buffers.back()->getMemBufferRef(), Ctx), Path));
      Members[sys::path::stem(Path)] = Modules.back().get();
      for (Function &F : *Modules.back()) {
        if (!F.isDeclarationForLinker() && !F.hasLocalLinkage()) {
          Defined.try_emplace(F.getName(), &F);
        }
      }
    }
    if (EC || Modules.empty()) {
      die(Dir + ": no members");
    }
  }

  // The first instruction of member:function that matches.
  const Instruction *find(StringRef Witness, function_ref<bool(const Instruction &)> Match) {
    auto [Member, Name] = Witness.split(':');
    Module *M = Members.lookup(Member);
    Function *F = M ? M->getFunction(Name) : nullptr;
    if (!F || F->isDeclaration()) {
      die("no AIR function " + Witness);
    }
    if (Error E = F->materialize()) {
      die(Witness + ": " + toString(std::move(E)));
    }
    for (Instruction &I : instructions(*F)) {
      if (Match(I)) {
        return &I;
      }
    }
    return nullptr;
  }

  // Gives M a copy of each inline (linkonce) AIR function it calls, with what that needs from its member.
  // Every member that calls one has its own copy, which compiling the member drops once it is inlined
  // everywhere.
  void copyInline(Module &M) {
    std::map<std::string, std::vector<std::string>> ByMember;
    for (Function &F : M) {
      if (Function *Air = F.isDeclaration() ? Defined.lookup(F.getName()) : nullptr;
          Air && Air->hasLinkOnceLinkage()) {
        ByMember[Air->getParent()->getModuleIdentifier()].push_back(F.getName().str());
      }
    }
    for (auto &[Path, Names] : ByMember) {
      std::unique_ptr<Module> Member = check(getLazyBitcodeModule(Bitcode.lookup(Path), M.getContext()),
                                             Path);
      std::vector<GlobalValue *> Copies;
      for (const std::string &Name : Names) {
        if (M.getFunction(Name)->isDeclaration()) {
          Copies.push_back(Member->getFunction(Name));
        }
      }
      // What the copies use that is local or inline in the member comes along; the rest stays declared.
      auto Inline = [](GlobalValue &GV, IRMover::ValueAdder Add) {
        if (GV.hasLinkOnceLinkage()) {
          Add(GV);
        }
      };
      if (Error E = IRMover(M).move(std::move(Member), Copies, Inline, false)) {
        die(Path + ": " + toString(std::move(E)));
      }
    }
  }

  // The slot of a virtual function in member:vtable, counted from the Itanium address point.
  std::optional<unsigned> slot(StringRef VTable, StringRef Function) {
    auto [Member, Name] = VTable.split(':');
    Module *M = Members.lookup(Member);
    GlobalVariable *G = M ? M->getGlobalVariable(Name, /*AllowInternal=*/true) : nullptr;
    if (!G || G->isDeclaration()) {
      die("no AIR vtable " + VTable);
    }
    if (Error E = G->materialize()) {
      die(VTable + ": " + toString(std::move(E)));
    }
    auto *Tables = dyn_cast<ConstantStruct>(G->getInitializer());
    const unsigned AddressPoint = 2;
    for (unsigned I = AddressPoint; Tables && I < Tables->getOperand(0)->getNumOperands(); ++I) {
      if (Tables->getOperand(0)->getOperand(I)->getName() == Function) {
        return I - AddressPoint;
      }
    }
    return std::nullopt;
  }
};

// Struct names repeat within a member and across members; each copy has one more numeric suffix.
static bool sameName(StructType *T, StringRef Name) {
  if (!T->hasName()) {
    return false;
  }
  StringRef N = T->getName();
  return N.consume_front(Name) &&
         (N.empty() || (N.starts_with(".") && N.find_first_not_of(".0123456789") == StringRef::npos));
}

// The decoded reachable code of one FP35 function, split into blocks.
struct Code {
  std::string Name;
  uint64_t Begin = 0, End = 0;
  std::map<uint64_t, Insn> Insns;
  std::map<uint64_t, std::vector<uint64_t>> Blocks;  // block start -> successors

  struct Table {
    uint64_t Base;
    std::vector<int32_t> Entries;
  };

  std::map<uint64_t, Table> Tables;  // br address -> the jump table it reads
};

// A function as lifted code calls it or is called.
struct Callee {
  enum Kind { Call, Nop, Zero, Trap, Probe } K = Call;

  Function *F = nullptr;  // the armv7 function
  // its type as FP35 passes it: an i64 where the armv7 type has an i32 for a long
  FunctionType *Fp35 = nullptr;
  int SRet = -1;  // the parameter that arrives in x8
  std::vector<std::string> C;  // the C++ type of each parameter, or "" where the name does not say
  std::map<unsigned, int64_t> Only;  // the one constant a row lets lifted code pass for a parameter
  // what a pointer result points to
  Val Result{Val::Any};
};

// What the typing of an FP35 function shows it to touch: the evidence a witness gives.
struct Facts {
  std::set<std::string> Fields;  // field keys it accesses or takes the address of
  std::set<std::pair<std::string, uint64_t>> Scales;  // types it indexes, with the scale
  std::map<int64_t, std::string> Objects;  // the typed objects in its frame
  // the frame offsets it accesses or takes the address of
  std::set<int64_t> Touched;
  // what its pointer result points to
  Val Result{Val::Any};
};

class Lift {
public:
  const Image &Img;
  const Decoder &Dec;
  LLVMContext &Ctx;
  Air &A;
  Module M;
  Table T;
  std::string Prefix;
  std::map<std::string, Field> Fields;  // by the key of the field row

  struct Element {
    StructType *Struct;
    uint64_t Size;
  };

  std::map<std::string, Element> Elements;  // by the key of the sizeof row
  StringMap<Val> Returns;
  StringMap<Callee> Callees;
  StringMap<Facts> Witnessed;
  std::set<std::string> Lifting;
  std::map<uint64_t, uint64_t> JumpTables;  // base -> size in bytes
  std::map<uint64_t, GlobalVariable *> Copies;
  std::map<std::string, unsigned> Opcodes;
  bool Quiet = false;

  Lift(const Image &Img, const Decoder &Dec, LLVMContext &Ctx, Air &A)
      : Img(Img), Dec(Dec), Ctx(Ctx), A(A), M("fp35", Ctx) {
    M.setDataLayout(A.Modules.front()->getDataLayout());
    M.setTargetTriple(A.Modules.front()->getTargetTriple());
  }

  std::set<std::string> Reported;

  void error(const Twine &Msg) {
    if (Quiet || !Reported.insert(Msg.str()).second) {
      return;
    }
    errs() << "fp35lift: " << Msg << "\n";
    ++Errors;
  }

  // An LLVM function type from a row; `ptr sret` marks the parameter SRet, and a number after a parameter's
  // type is the one value it takes, kept in Only.
  FunctionType *functionType(StringRef Text, StringRef Where, int &SRet, std::map<unsigned, int64_t> &Only) {
    std::string S = Text.str();
    if (size_t At = S.find("ptr sret"); At != std::string::npos) {
      SRet = std::count(S.begin(), S.begin() + At, ',');
      S.erase(At + 3, 5);
    }
    for (size_t End = S.find_first_of(",)"); End != std::string::npos; End = S.find_first_of(",)", End + 1)) {
      size_t Space = S.rfind(' ', End);
      int64_t Value;
      if (Space == std::string::npos || StringRef(S).slice(Space + 1, End).getAsInteger(10, Value)) {
        continue;
      }
      Only[std::count(S.begin(), S.begin() + End, ',')] = Value;
      S.erase(Space, End - Space);
      End = Space;
    }
    SMDiagnostic Err;
    auto *FT = dyn_cast_or_null<FunctionType>(parseType(S, Err, M));
    if (!FT) {
      die(Where + ": not an LLVM function type: " + Text);
    }
    return FT;
  }

  // Whether FP35 passes the C++ type C as the LLVM type T.
  static bool passes(StringRef C, Type *T) {
    if (C.empty()) {
      return true;
    }
    if (C.ends_with("*")) {
      return T->isPointerTy();
    }
    if (C == "float" || C == "double") {
      return C == "float" ? T->isFloatTy() : T->isDoubleTy();
    }
    if (C == "bool") {
      return T->isIntegerTy(1);
    }
    if (unsigned Size = scalar(C)) {
      return T->isIntegerTy(8 * Size);
    }
    if (word(C)) {
      return T->isIntegerTy(64);
    }
    return T->isPointerTy() || T->isIntegerTy(32) ||
           T == ArrayType::get(Type::getInt32Ty(T->getContext()), 1);
  }

  // How lifted code calls Name, or Problem.
  const Callee *callee(StringRef Name, std::string &Problem) {
    if (auto It = Callees.find(Name); It != Callees.end()) {
      return &It->second;
    }
    Callee Out;
    bool Lifted = (bool)T.find("lift", Name);
    Table::Match R = Lifted ? T.find("lift", Name) : T.find("call", Name);
    static const std::map<StringRef, Callee::Kind> Kinds = {
        {"nop", Callee::Nop}, {"zero", Callee::Zero}, {"trap", Callee::Trap}, {"probe", Callee::Probe}};
    if (auto It = R && !Lifted ? Kinds.find(R.R->Value) : Kinds.end(); It != Kinds.end()) {
      Out.K = It->second;
      return &(Callees[Name] = Out);
    }
    Function *Air = A.Defined.lookup(Name);
    // Without a prefix a lifted function replaces AIR's of its name at link time, which only an override row
    // makes possible for a strong one; a weak one would lose its body to ours without an error.
    if (Lifted && Prefix.empty() && Air && (R.R->Value != "-" || Air->isWeakForLinker())) {
      return Problem = (Name + " is lifted without a prefix and AIR defines it: only a strong AIR function "
                               "lifted with value - may be replaced")
                           .str(),
             nullptr;
    }
    FunctionType *Armv7;
    if (R && R.R->Value != "-") {
      Out.Fp35 = functionType(R.R->Value, R.R->Where, Out.SRet, Out.Only);
      int SRet;
      std::map<unsigned, int64_t> Only;
      Armv7 = R.R->Armv7 == "-" ? Out.Fp35 : functionType(R.R->Armv7, R.R->Where, SRet, Only);
    } else if (Air) {
      Armv7 = Air->getFunctionType();
      for (unsigned I = 0; I < Air->arg_size(); ++I) {
        if (Air->hasParamAttribute(I, Attribute::StructRet)) {
          Out.SRet = I;
        } else if (Air->hasParamAttribute(I, Attribute::ByVal)) {
          return Problem = (Name + " takes a byval argument").str(), nullptr;
        }
      }
    } else {
      return Problem = ("calls " + Name + ", which AIR does not define and no lift or call row covers").str(),
             nullptr;
    }

    Mangled Name0 = mangled(Name);
    unsigned Fixed = Armv7->getNumParams() - (Out.SRet >= 0);
    if (Name0.Known && Fixed == Name0.Params.size() + 1 && !Name0.Class.empty()) {
      Name0.Params.insert(Name0.Params.begin(), Name0.Class + "*");
    }
    if (Name0.Known && (Fixed != Name0.Params.size() || Name0.Variadic != Armv7->isVarArg())) {
      return Problem = (Name + " has " + Twine(Name0.Params.size()) + " parameters by its name and " +
                        Twine(Fixed) + " by its type")
                           .str(),
             nullptr;
    }
    Out.C = Name0.Known ? Name0.Params : std::vector<std::string>(Fixed);
    if (Out.SRet >= 0) {
      Out.C.insert(Out.C.begin() + Out.SRet, "");
    }
    if (!Out.Fp35) {
      std::vector<Type *> Params(Armv7->param_begin(), Armv7->param_end());
      for (unsigned I = 0; I < Params.size(); ++I) {
        if (Params[I]->isIntegerTy(32) && (Out.C[I] == "long" || Out.C[I] == "unsigned long")) {
          Params[I] = Type::getInt64Ty(Ctx);
        }
      }
      Out.Fp35 = FunctionType::get(Armv7->getReturnType(), Params, Armv7->isVarArg());
    }
    auto Narrowed = [&](Type *Fp35, Type *Here) {
      return Fp35 == Here || (Fp35->isIntegerTy(64) && Here->isIntegerTy(32));
    };
    bool Same = Out.Fp35->getNumParams() == Armv7->getNumParams() &&
                Narrowed(Out.Fp35->getReturnType(), Armv7->getReturnType());
    for (unsigned I = 0; Same && I < Armv7->getNumParams(); ++I) {
      Same = Narrowed(Out.Fp35->getParamType(I), Armv7->getParamType(I));
    }
    if (!Same) {
      return Problem =
                 (Name + ": its armv7 type differs from its FP35 type in more than an i32 for an i64").str(),
             nullptr;
    }
    for (unsigned I = 0; I < Out.C.size(); ++I) {
      if (!passes(Out.C[I], Out.Fp35->getParamType(I))) {
        return Problem = (Name + ": parameter " + Twine(I) + " is " + Out.C[I] +
                          " by its name, which its type contradicts")
                             .str(),
               nullptr;
      }
      // An object that registers cannot carry is passed by reference.
      if (Out.Fp35->getParamType(I)->isPointerTy() && !Out.C[I].empty() && Out.C[I].back() != '*') {
        Out.C[I] += '*';
      }
    }

    // Integers narrower than 32 bits cross the wasm ABI extended, as AIR declares them or as their C type
    // says.
    Out.F = cast<Function>(M.getOrInsertFunction(((Lifted ? Prefix : "") + Name).str(), Armv7).getCallee());
    auto Extend = [&](Type *Ty, StringRef C, auto AirHas, auto Add) {
      if (!Ty->isIntegerTy() || Ty->getIntegerBitWidth() >= 32) {
        return true;
      }
      if (Air ? AirHas(Attribute::SExt) : C == "char" || C == "signed char" || C == "short") {
        Add(Attribute::SExt);
      } else if (Air ? AirHas(Attribute::ZExt) : Ty->isIntegerTy(1) || C.starts_with("unsigned")) {
        Add(Attribute::ZExt);
      } else {
        return false;
      }
      return true;
    };
    bool Extended = Extend(
        Armv7->getReturnType(), "", [&](auto K) { return Air->hasRetAttribute(K); },
        [&](auto K) { Out.F->addRetAttr(K); });
    for (unsigned I = 0; I < Armv7->getNumParams(); ++I) {
      Extended &= Extend(
          Armv7->getParamType(I), Out.C[I], [&](auto K) { return Air->hasParamAttribute(I, K); },
          [&](auto K) { Out.F->addParamAttr(I, K); });
    }
    if (!Extended) {
      return Problem =
                 (Name +
                  ": a narrow integer needs the AIR declaration or a mangled name to say how it extends")
                     .str(),
             nullptr;
    }
    if (Table::Match Pointee = T.find("result", Name)) {
      Out.Result = obj(Pointee.value());
    }
    if (Out.SRet >= 0 && Out.Result.K == Val::Obj) {
      Out.C[Out.SRet] = Out.Result.Type + "*";
    }
    return &(Callees[Name] = Out);
  }

  // The lifted copy of FP35 read-only bytes [B, E).
  GlobalVariable *copy(uint64_t B, uint64_t E) {
    GlobalVariable *&G = Copies[B];
    if (!G) {
      G = new GlobalVariable(
          M, ArrayType::get(Type::getInt8Ty(Ctx), E - B), true, GlobalValue::PrivateLinkage,
          ConstantDataArray::getRaw(Img.bytes(B, E - B), E - B, Type::getInt8Ty(Ctx)), "fp35." + hex(B));
    }
    return G;
  }

  std::pair<uint64_t, uint64_t> constant(uint64_t C) const {
    auto It = JumpTables.upper_bound(C);
    if (It != JumpTables.begin() && C < std::prev(It)->first + std::prev(It)->second) {
      return {std::prev(It)->first, std::prev(It)->first + std::prev(It)->second};
    }
    return Img.constant(C);
  }

  std::optional<Field> field(StringRef Type, int64_t Off) const {
    Table::Match R = T.find("field", fieldKey(Type, Off));
    if (!R) {
      return std::nullopt;
    }
    Field F = Fields.at(*R.Key);
    F.Value = R.value();
    return F;
  }

  const Element *element(StringRef Type) const {
    Table::Match R = T.find("sizeof", Type);
    return R ? &Elements.at(*R.Key) : nullptr;
  }

  // The FP35 size of a type, or 0 where no row gives it.
  uint64_t size(StringRef Type) const {
    if (unsigned Size = scalar(Type)) {
      return Size;
    }
    if (word(Type)) {
      return 8;
    }
    const Element *E = element(Type);
    return E ? E->Size : 0;
  }

  // What an object of the FP35 type C starts with: {its base class or first member object, ""}, or {"", T}
  // where it starts with a pointer to T.
  std::pair<std::string, std::string> starts(StringRef C) const {
    std::optional<Field> F = C.empty() || scalar(C) || word(C) ? std::nullopt : field(C, 0);
    StringRef V = F ? StringRef(F->Value) : "";
    if (V.consume_front("obj:") || V.consume_front("base:")) {
      return {V.str(), ""};
    }
    return {"", V.consume_front("ptr:") ? V.str() : ""};
  }

  // The type T where an object of the FP35 type C holds a T* first, itself or in what it starts with.
  std::string wraps(StringRef C) const {
    auto [Object, Pointee] = starts(C);
    return Object.empty() ? Pointee : wraps(Object);
  }

  // Whether a pointer to the FP35 type Have may be passed where one to Want is expected: the same type,
  // untyped bytes, a base class, a type that holds first what Have is, or for a void** anything that holds a
  // pointer first. The address of a plain scalar member has no class to compare.
  bool fits(StringRef Have, StringRef Want) const {
    if (Have == Want || Want == "void" || scalar(Want) == 1 || scalar(Have) || Have == "long") {
      return true;
    }
    if (Want == "void*") {
      return Have.ends_with("*") || !wraps(Have).empty();
    }
    std::string Base = starts(Have).first;
    return (!Base.empty() && fits(Base, Want)) || (Have.ends_with("*") && wraps(Want) == Have.drop_back());
  }

  // What a register holds that carries an object of the FP35 type C by value.
  Val held(StringRef C) const {
    std::string Pointee = wraps(C);
    return Pointee.empty() ? Val{Val::Any} : obj(Pointee);
  }

  void resolveRows();
  bool decode(StringRef Name, Code &C);
  const Facts &facts(StringRef Name);
  Val returns(StringRef Name);
  void lift(StringRef Name);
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

static const std::map<StringRef, Access> Accesses = {
    {"X", {8, false}},  {"W", {4, false}},  {"BB", {1, false}}, {"HH", {2, false}},
    {"SW", {4, true}},  {"SBW", {1, true}}, {"SBX", {1, true}}, {"SHW", {2, true}},
    {"SHX", {2, true}}, {"D", {8, false}},  {"S", {4, false}}};

struct Memory {
  bool Load, Pair;
  Access Acc;
  MemOperand Mem;
  unsigned First;  // operand number of the first data register
};

static std::optional<Memory> memory(const Decoder &Dec, const Insn &In) {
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

static uint64_t logicalImmediate(uint64_t Enc, unsigned Bits) {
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

static bool isBranch(StringRef Op) {
  return Op == "B" || Op == "Bcc" || Op.starts_with("CBZ") || Op.starts_with("CBNZ") ||
         Op.starts_with("TBZ") || Op.starts_with("TBNZ");
}

static int64_t branchTarget(const Insn &In) {
  return In.Addr + 4 * In.imm(In.I.getNumOperands() - 1);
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
  auto Returns = [&](const Insn &In) {
    const std::string *Target = In.Op == "BL" ? Img.function(branchTarget(In)) : nullptr;
    if (In.Op == "BL" && !Target) {
      Target = Img.import(branchTarget(In));
    }
    Table::Match R = Target ? T.find("call", *Target) : Table::Match();
    return !(R && R.R->Value == "trap");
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
    if (In.Op == "RET" || !Returns(In)) {
      continue;
    }
    if (In.Op == "B") {
      Reach(branchTarget(In), true);
    } else if (isBranch(In.Op)) {
      Reach(branchTarget(In), true), Reach(A + 4, true);
    } else if (In.Op != "BR") {
      Work.push_back(A + 4);
    } else {
      // clang's -O0 switch, the one shape accepted: the index is compared, spilled, and reloaded for the
      // table.
      //   cmp xI, #N; str xI, [sp, #S]; b.hi default; adrp xT; add xT, xT, #lo; ldr xJ, [sp, #S];
      //   ldrsw xE, [xT, xJ, lsl #2]; add xA, xT, xE; br xA
      static const char *const Shape[] = {"SUBSXri", "STRXui", "Bcc",      "ADRP",
                                          "ADDXri",  "LDRXui", "LDRSWroX", "ADDXrs"};
      const Insn *P[8];
      bool Ok = true;
      for (unsigned K = 0; K < 8 && Ok; ++K) {
        auto F = C.Insns.find(A - 32 + 4 * K);
        Ok = F != C.Insns.end() && F->second.Op == Shape[K];
        P[K] = Ok ? &F->second : nullptr;
      }
      auto R = [&](unsigned K, unsigned N) { return Dec.reg(*P[K], N)->Idx; };
      Ok = Ok && R(0, 0) == ZR && !P[0]->imm(3) && R(1, 0) == R(0, 1) && R(1, 1) == SP && P[2]->imm(0) == 8 &&
           R(4, 0) == R(3, 0) && R(4, 1) == R(3, 0) && !P[4]->imm(3) && R(5, 1) == SP &&
           P[5]->imm(2) == P[1]->imm(2) && R(6, 1) == R(3, 0) && R(6, 2) == R(5, 0) && !P[6]->imm(3) &&
           P[6]->imm(4) && R(7, 1) == R(3, 0) && R(7, 2) == R(6, 0) && !P[7]->imm(3) && R(0, 0) == ZR &&
           Dec.reg(In, 0)->Idx == R(7, 0);
      if (!Ok) {
        return error(Name + ": indirect branch at " + hex(A) + " is not a recognised jump table"), false;
      }
      Code::Table &Tab = C.Tables[A];
      Tab.Base = (P[3]->Addr & ~0xFFFULL) + (P[3]->imm(1) << 12) + P[4]->imm(2);
      unsigned Count = P[0]->imm(2) + 1;
      StringRef Bytes = Img.bytes(Tab.Base, 4 * Count);
      for (unsigned I = 0; I < Count; ++I) {
        Tab.Entries.push_back(support::endian::read32le(Bytes.data() + 4 * I));
        Reach(Tab.Base + Tab.Entries.back(), true);
      }
      JumpTables[Tab.Base] = 4 * Count;
    }
  }
  // The index a table reads is the one compared only if nothing else enters between the compare and the
  // branch.
  for (auto &[A, Tab] : C.Tables) {
    for (uint64_t P = A - 28; P <= A; P += 4) {
      if (P != A - 20 && Leaders.count(P)) {
        error(Name + ": a branch enters the jump table dispatch at " + hex(P));
      }
    }
  }
  for (auto I = C.Insns.begin(); I != C.Insns.end(); ++I) {
    if (!Leaders.count(I->first)) {
      continue;
    }
    auto J = I;
    while (true) {
      StringRef Op = J->second.Op;
      if (Op == "RET" || Op == "BR" || isBranch(Op) || !Returns(J->second)) {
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
    } else if (Last.Op != "RET" && Returns(Last)) {
      S = {Last.Addr + 4};
    }
  }
  return Errors == Before;
}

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

  void enter();
  void alu(const Insn &In);
  void memoryAccess(const Insn &In, const Memory &Mem);
  void floating(const Insn &In);
  void call(const std::string &Name, Value *Target);
  void returnFrom();
  void instruction(const Insn &In);

public:
  FunctionLifter(Lift &L, Code Code, Function *F, const Callee &Self, Facts *Witness)
      : L(L), Dec(L.Dec), C(std::move(Code)), F(F), Self(Self), Witness(Witness), Ctx(F->getContext()),
        B(Ctx), I1(B.getInt1Ty()), I8(B.getInt8Ty()), I32(B.getInt32Ty()), I64(B.getInt64Ty()) {}

  Val run();
};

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

Val Lift::returns(StringRef Name) {
  if (auto It = Returns.find(Name); It != Returns.end()) {
    return It->second;
  }
  if (Lifting.count(Name.str())) {
    return {Val::Any};
  }
  lift(Name);
  auto It = Returns.find(Name);
  return It == Returns.end() ? Val{Val::Any} : It->second;
}

void Lift::lift(StringRef Name) {
  if (Returns.count(Name) || Lifting.count(Name.str())) {
    return;
  }
  std::string Problem;
  const Callee *Self = callee(Name, Problem);
  if (!Self) {
    return error(Problem);
  }
  Code C;
  if (!decode(Name, C)) {
    return;
  }
  if (!Self->F->isDeclaration()) {
    return error(Name + " is lifted twice");
  }
  Lifting.insert(Name.str());
  Val Result = FunctionLifter(*this, std::move(C), Self->F, *Self, nullptr).run();
  Returns[Name] = Self->Result.K == Val::Obj ? Self->Result : Result;
  Lifting.erase(Name.str());
}

// What the typing of the FP35 function Name shows it to touch. Its type is AIR's, a row's, or read off its
// name.
const Facts &Lift::facts(StringRef Name) {
  auto [It, New] = Witnessed.try_emplace(Name);
  Facts &Seen = It->second;  // the entry stays where it is while typing adds others
  if (!New) {
    return Seen;
  }
  bool WasQuiet = std::exchange(Quiet, true);
  std::string Problem;
  Callee Self;
  if (const Callee *Known = callee(Name, Problem); Known && Known->K == Callee::Call) {
    Self = *Known;
  } else {
    Mangled N = mangled(Name);
    if (!N.Known) {
      die("the witness " + Name +
          " has no type: AIR does not define it, no row gives one, and its name is not mangled");
    }
    if (!N.Class.empty()) {
      N.Params.insert(N.Params.begin(), N.Class + "*");
    }
    std::vector<Type *> Params;
    for (const std::string &C : N.Params) {
      Params.push_back(C.back() == '*' ? (Type *)PointerType::getUnqual(Ctx)
                       : C == "float"  ? Type::getFloatTy(Ctx)
                       : C == "double" ? Type::getDoubleTy(Ctx)
                       : C == "bool"   ? Type::getInt1Ty(Ctx)
                       : scalar(C)     ? Type::getIntNTy(Ctx, 8 * scalar(C))
                                       : Type::getInt64Ty(Ctx));
    }
    Self.Fp35 = FunctionType::get(Type::getVoidTy(Ctx), Params, false);
    Self.C = N.Params;
  }
  Code C;
  if (decode(Name, C)) {
    Self.F = Function::Create(Self.F ? Self.F->getFunctionType() : Self.Fp35, GlobalValue::InternalLinkage,
                              "", M);
    Val Result = FunctionLifter(*this, std::move(C), Self.F, Self, &Seen).run();
    Seen.Result = Self.Result.K == Val::Obj ? Self.Result : Result;
    Self.F->eraseFromParent();
  }
  Quiet = WasQuiet;
  return Seen;
}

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

int main(int argc, char **argv) {
  SmallVector<StringRef, 4> Tables;
  std::string Prefix;
  for (int I = 4; I < argc; ++I) {
    StringRef Arg = argv[I];
    if ((Arg == "--control" || Arg == "--prefix") && I + 1 < argc) {
      (Arg == "--control" ? Control : Prefix) = argv[++I];
    } else {
      Tables.push_back(Arg);
    }
  }
  if (argc < 5 || Tables.empty()) {
    errs() << Usage;
    return 2;
  }
  Image Img(argv[1]);
  Decoder Dec;
  LLVMContext Ctx;
  Air A(Ctx, argv[2]);
  Lift L(Img, Dec, Ctx, A);
  L.Prefix = Prefix;
  for (StringRef T : Tables) {
    L.T.load(T);
  }
  L.resolveRows();
  for (auto &[Name, R] : L.T.kind("lift")) {
    if (!StringRef(Name).contains('*')) {
      L.lift(Name);
    }
  }
  if (Errors) {
    die(Twine(Errors) + " problems, nothing written");
  }
  // Typing a witness declares what it calls; nothing lifted uses those.
  for (Function &F : make_early_inc_range(L.M)) {
    if (F.isDeclaration() && F.use_empty()) {
      F.eraseFromParent();
    }
  }
  A.copyInline(L.M);
  if (verifyModule(L.M, &errs())) {
    die("the lifted module does not verify");
  }
  std::error_code EC;
  raw_fd_ostream Out(argv[3], EC);
  WriteBitcodeToFile(L.M, Out);
  Out.close();
  if (EC || Out.has_error()) {
    die(Twine("cannot write ") + argv[3]);
  }
  unsigned Count = 0;
  std::string List;
  for (auto &[Op, N] : L.Opcodes) {
    Count += N, List += " " + Op;
  }
  outs() << "fp35lift: " << L.Returns.size() << " functions, " << Count << " instructions; opcodes:" << List
         << "\n";
}
