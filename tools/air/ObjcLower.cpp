// Pass plugin "objc-lower": make AIR's Objective-C (Apple non-fragile ABI, armv7) runnable on the wasm
// runtime in reflashed/objc/. Run before freeze-layout.
//   - objc_msgSend[_stret](...) / objc_msgSendSuper2[_stret](...) become an IMP lookup
//     (objc_msg_lookup / objc_msg_lookup_super2) and a direct indirect call with the call site's own
//     signature; a nil receiver selects a per-signature function that returns zero.
//   - Selector name strings (OBJC_METH_VAR_NAME_*) become linkonce_odr "objc.sel.<name>" globals, so a
//     selector has one address across modules: selector refs, method lists and @selector() compare by
//     pointer.
//   - The module's class / category lists (normally found through Mach-O sections) are handed to
//     objc_register_module() from a global constructor.
#include "llvm/IR/PassManager.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Constants.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Transforms/Utils/ModuleUtils.h"
#include "llvm/Support/raw_ostream.h"
#include <map>
using namespace llvm;

namespace {

// selectors of Foundation's variadic methods -> number of fixed arguments after self and _cmd
static unsigned variadicFixed(Value *sel) {
  auto *L = dyn_cast<LoadInst>(sel);
  if (!L) {
    return 0;
  }
  auto *G = dyn_cast<GlobalVariable>(L->getPointerOperand()->stripPointerCasts());
  if (!G || !G->hasInitializer()) {
    return 0;
  }
  auto *N = dyn_cast<GlobalVariable>(G->getInitializer()->stripPointerCasts());
  if (!N || !N->getName().starts_with("objc.sel.")) {
    return 0;
  }
  StringRef s = N->getName().drop_front(9);
  static const std::pair<const char *, unsigned> V[] = {{"stringWithFormat:", 1},
                                                        {"initWithFormat:", 1},
                                                        {"appendFormat:", 1},
                                                        {"stringByAppendingFormat:", 1},
                                                        {"localizedStringWithFormat:", 1},
                                                        {"initWithFormat:locale:", 2},
                                                        {"arrayWithObjects:", 1},
                                                        {"initWithObjects:", 1},
                                                        {"dictionaryWithObjectsAndKeys:", 1},
                                                        {"initWithObjectsAndKeys:", 1},
                                                        {"setWithObjects:", 1},
                                                        {"raise:format:", 2},
                                                        {"predicateWithFormat:", 1},
                                                        {"orderedSetWithObjects:", 1},
                                                        {"logWithFormat:", 1}};
  for (auto &v : V) {
    if (s == v.first) {
      return v.second;
    }
  }
  return 0;
}

struct ObjcLower : PassInfoMixin<ObjcLower> {
  std::map<FunctionType *, Function *> nilFns;

  Function *nilFn(Module &M, FunctionType *FT) {
    auto it = nilFns.find(FT);
    if (it != nilFns.end()) {
      return it->second;
    }
    std::string name = "objc.nil." + std::to_string(nilFns.size());
    Function *F = Function::Create(FT, GlobalValue::InternalLinkage, name, &M);
    IRBuilder<> B(BasicBlock::Create(M.getContext(), "", F));
    Type *R = FT->getReturnType();
    if (R->isVoidTy()) {
      B.CreateRetVoid();
    } else {
      B.CreateRet(Constant::getNullValue(R));
    }
    nilFns[FT] = F;
    return F;
  }

  PreservedAnalyses run(Module &M, ModuleAnalysisManager &) {
    LLVMContext &C = M.getContext();
    Type *P = PointerType::getUnqual(C), *I32 = Type::getInt32Ty(C);
    unsigned nsend = 0, nsel = 0, nvar = 0;

    // 1. selector strings
    std::vector<GlobalVariable *> names;
    for (GlobalVariable &G : M.globals()) {
      if (G.getName().starts_with("OBJC_METH_VAR_NAME_") && G.hasInitializer()) {
        names.push_back(&G);
      }
    }
    for (GlobalVariable *G : names) {
      auto *CDA = dyn_cast<ConstantDataArray>(G->getInitializer());
      if (!CDA || !CDA->isCString()) {
        continue;
      }
      std::string nm = "objc.sel." + CDA->getAsCString().str();
      GlobalVariable *U = M.getGlobalVariable(nm, true);
      if (!U) {
        U = new GlobalVariable(M, CDA->getType(), true, GlobalValue::LinkOnceODRLinkage, CDA, nm);
        U->setAlignment(Align(1));
      }
      G->replaceAllUsesWith(U);
      G->eraseFromParent();
      nsel++;
    }

    // 2. message sends
    FunctionCallee Look = M.getOrInsertFunction("objc_msg_lookup", P, P, P);
    FunctionCallee LookS = M.getOrInsertFunction("objc_msg_lookup_super2", P, P, P);
    std::vector<CallBase *> sends;
    for (Function &F : M) {
      for (BasicBlock &BB : F) {
        for (Instruction &I : BB) {
          if (auto *CB = dyn_cast<CallBase>(&I)) {
            if (auto *T = dyn_cast<Function>(CB->getCalledOperand())) {
              StringRef n = T->getName();
              if (n == "objc_msgSend" || n == "objc_msgSend_stret" || n == "objc_msgSendSuper2" ||
                  n == "objc_msgSendSuper2_stret") {
                sends.push_back(CB);
              }
            }
          }
        }
      }
    }
    for (CallBase *CB : sends) {
      StringRef n = cast<Function>(CB->getCalledOperand())->getName();
      bool stret = n.ends_with("_stret"), super = n.contains("Super2");
      unsigned ri = stret ? 1 : 0;  // receiver (or objc_super*) argument, selector follows it
      IRBuilder<> B(CB);
      Value *recv = CB->getArgOperand(ri), *sel = CB->getArgOperand(ri + 1);
      Value *imp;
      FunctionType *VT = nullptr;  // variadic type to re-make the call with (see below)
      if (!CB->getFunctionType()->isVarArg()) {
        if (unsigned fixed = variadicFixed(sel)) {
          FunctionType *OT = CB->getFunctionType();
          unsigned nf = ri + 2 + fixed;
          if (OT->getNumParams() > nf) {
            VT = FunctionType::get(OT->getReturnType(),
                                   ArrayRef<Type *>(OT->param_begin(), OT->param_begin() + nf), true);
          }
        }
      }
      if (super) {
        imp = B.CreateCall(LookS, {recv, sel});
        CB->setArgOperand(ri, B.CreateLoad(P, recv));  // objc_super { receiver, class }
      } else {
        Value *found = B.CreateCall(Look, {recv, sel});
        imp = B.CreateSelect(B.CreateIsNull(recv), nilFn(M, VT ? VT : CB->getFunctionType()), found);
      }
      CB->setCalledOperand(imp);
      nsend++;
      // a variadic method sent where its declaration was not visible: armv7 passes the extra arguments as
      // plain ones, wasm needs them in the vararg buffer, so the call is re-made with the method's variadic
      // type
      if (VT) {
        std::vector<Value *> args(CB->arg_begin(), CB->arg_end());
        CallBase *N;
        if (auto *II = dyn_cast<InvokeInst>(CB)) {
          N = InvokeInst::Create(VT, imp, II->getNormalDest(), II->getUnwindDest(), args, "", CB);
        } else {
          N = CallInst::Create(VT, imp, args, "", CB);
        }
        N->setCallingConv(CB->getCallingConv());
        CB->replaceAllUsesWith(N);
        N->takeName(CB);
        CB->eraseFromParent();
        nvar++;
      }
    }

    // 3. registration of classes and categories
    auto list = [&](const char *name) -> std::pair<Constant *, unsigned> {
      GlobalVariable *G = M.getGlobalVariable(name, true);
      if (!G || !G->hasInitializer()) {
        return {ConstantPointerNull::get(cast<PointerType>(P)), 0};
      }
      return {G, (unsigned)cast<ArrayType>(G->getValueType())->getNumElements()};
    };
    auto cl = list("OBJC_LABEL_CLASS_$"), ca = list("OBJC_LABEL_CATEGORY_$"),
         nl = list("OBJC_LABEL_NONLAZY_CLASS_$"), nc = list("OBJC_LABEL_NONLAZY_CATEGORY_$");
    if (cl.second || ca.second) {
      FunctionCallee Reg = M.getOrInsertFunction("objc_register_module", Type::getVoidTy(C), P, I32, P, I32,
                                                 P, I32, P, I32);
      Function *Init = Function::Create(FunctionType::get(Type::getVoidTy(C), false),
                                        GlobalValue::InternalLinkage, "objc.module.init", &M);
      IRBuilder<> B(BasicBlock::Create(C, "", Init));
      B.CreateCall(Reg, {cl.first, B.getInt32(cl.second), ca.first, B.getInt32(ca.second), nl.first,
                         B.getInt32(nl.second), nc.first, B.getInt32(nc.second)});
      B.CreateRetVoid();
      appendToGlobalCtors(M, Init, 101);
    }
    if (nsend || nsel || cl.second || ca.second) {
      errs() << "objc-lower: sends=" << nsend << " selectors=" << nsel << " variadic-fixed=" << nvar
             << " classes=" << cl.second << " categories=" << ca.second << "\n";
    }
    return PreservedAnalyses::none();
  }
};
}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "ObjcLower", "0.1", [](PassBuilder &PB) {
            PB.registerPipelineParsingCallback(
                [](StringRef N, ModulePassManager &MPM, ArrayRef<PassBuilder::PipelineElement>) {
                  if (N == "objc-lower") {
                    MPM.addPass(ObjcLower());
                    return true;
                  }
                  return false;
                });
          }};
}
