#include "lift.h"
#include "usage.h"
#include "llvm/Bitcode/BitcodeWriter.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Support/FileSystem.h"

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
