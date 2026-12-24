// The whole run: which function is lifted how, and what the tables say of its callees and types.
#pragma once

#include "air.h"
#include "cpp_types.h"
#include "image.h"
#include "instructions.h"
#include "table.h"
#include "values.h"
#include "llvm/AsmParser/Parser.h"
#include "llvm/Support/SourceMgr.h"
#include <set>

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

  // How lifted code calls Name, or Problem.
  const Callee *callee(StringRef Name, std::string &Problem);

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

  // What the tables say of FP35's types (types.cpp)
  std::optional<Field> field(StringRef Type, int64_t Off) const;
  const Element *element(StringRef Type) const;
  // The size of a type, or 0 where no row gives it
  uint64_t size(StringRef Type) const;
  // Its base class or first member object, or what the pointer it starts with points to
  std::pair<std::string, std::string> starts(StringRef C) const;
  std::string wraps(StringRef C) const;
  // Whether a pointer to Have may be passed where one to Want is expected
  bool fits(StringRef Have, StringRef Want) const;
  Val held(StringRef C) const;

  void resolveRows();
  bool comesBack(const Insn &In);
  bool readJumpTable(const Insn &Br, Code &C);
  void checkDispatchEntries(StringRef Name, const Code &C, const std::set<uint64_t> &Leaders);
  void findSuccessors(Code &C, const std::set<uint64_t> &Leaders);
  bool decode(StringRef Name, Code &C);
  const Facts &facts(StringRef Name);
  Val returns(StringRef Name);
  void lift(StringRef Name);
};
