#pragma once

#include "support.h"
#include "llvm/BinaryFormat/MachO.h"
#include "llvm/Demangle/Demangle.h"
#include "llvm/Object/MachO.h"
#include "llvm/Support/MemoryBuffer.h"
#include <set>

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
