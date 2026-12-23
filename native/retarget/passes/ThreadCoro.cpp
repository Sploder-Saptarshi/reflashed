// Pass plugin "thread-coro": the player's background threads as coroutines.
// The page has one thread. AIR's file, data-feed and decode threads are loops that sleep in one place, at the
// top level of the thread function: TThreadWait::Wait or DoSleep. This pass marks those functions as LLVM
// switched-resume coroutines with a suspend point at each of these calls; LLVM's own coro passes (in
// default<O2>) do the splitting.
//   call i1 Wait(w, ms)   ->  reflashed_coro_wait(w, ms); suspend; reflashed_coro_woken()
//   call void DoSleep(ms) ->  reflashed_coro_wait(null, ms); suspend
//   (a helper that sleeps itself, as FileStream::FileThreadCommandReset, is inlined into the thread first)
//   NetConnection's threads (RTMP) sleep further down, and wait inside CTSSLSocket's connect and receive
//   (platform/system/player_sockets.c): there everything that may wait is inlined, DoYield is a DoSleep(0),
//   and before connect and receive (and THttpPost::Read, for RTMP in HTTP)
//     if (reflashed_sock_wait_connect(s, host, port, secure) / reflashed_sock_wait_recv(s)) suspend
//   ret                   ->  reflashed_coro_done(); free the frame; ret
// platform/threads/background_threads.c keeps the list of coroutines and resumes them (frame word 0 is the
// resume function).
//   opt -load-pass-plugin=./ThreadCoro.so -passes=thread-coro in.ll -o out.ll      (after freeze-layout and
//   lowerinvoke)
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/PassManager.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Transforms/Utils/BasicBlockUtils.h"
#include "llvm/Transforms/Utils/Cloning.h"
using namespace llvm;

namespace {
const char *const Threads[] = {"_ZN10FileStream10FileThreadEv",
                               "_ZN9NetStream14DataFeedThreadEv",
                               "_ZN10FlashVideo14AsyncAVDecoder17VideoDecodeThreadEv",
                               "_ZN10FlashVideo14AsyncAVDecoder17AudioDecodeThreadEv",
                               "_ZN20VP6VideoDecompressor10threadFuncEPS_",
                               "_ZN13FileReference22RunLocalLoadThreadBodyEPv",
                               "_ZN13FileReference22RunLocalSaveThreadBodyEPv",
                               "_ZN7avmplus16ShaderJobManager6ThreadEPNS0_10ThreadInfoE",
                               "_ZN10Microphone10ThreadBodyEv"};

const char *const DeepThreads[] = {"_ZN15NetConnectionIO18RunWriteThreadBodyEPv",
                                   "_ZN15NetConnectionIO17RunReadThreadBodyEPv"};

struct ThreadCoro : PassInfoMixin<ThreadCoro> {
  static bool sleeps(CallInst &K) {
    Function *G = K.getCalledFunction();
    return G && (G->getName() == "_ZN11TThreadWait4WaitEj" || G->getName() == "_ZN11TThreadWait7DoSleepEi");
  }

  static bool named(CallInst &K, StringRef N) {
    Function *G = K.getCalledFunction();
    return G && G->getName() == N;
  }

  static bool connects(CallInst &K) {
    return named(K, "_ZN11CTSSLSocket7ConnectEPKcib") || named(K, "_ZN11CTSSLSocket10ConnectSSLEPKcib");
  }

  static bool receives(CallInst &K) { return named(K, "_ZN11CTSSLSocket7ReceiveEPci"); }

  static bool reads(CallInst &K) { return named(K, "_ZN9THttpPost4ReadEPci"); }

  static bool blocks(CallInst &K) {
    return sleeps(K) || connects(K) || receives(K) || reads(K) || named(K, "_ZN11TThreadWait7DoYieldEv");
  }

  static bool mayBlock(Function *G, SmallPtrSetImpl<Function *> &Seen) {
    if (!G || G->isDeclaration() || !Seen.insert(G).second) {
      return false;
    }
    for (Instruction &I : instructions(*G)) {
      if (auto *K = dyn_cast<CallInst>(&I)) {
        if (blocks(*K) || mayBlock(K->getCalledFunction(), Seen)) {
          return true;
        }
      }
    }
    return false;
  }

  static void inlineAll(Function &F) {
    for (int round = 0; round < 12; round++) {
      SmallVector<CallInst *, 16> calls;
      for (Instruction &I : instructions(F)) {
        if (auto *K = dyn_cast<CallInst>(&I)) {
          SmallPtrSet<Function *, 16> Seen;
          if (mayBlock(K->getCalledFunction(), Seen)) {
            calls.push_back(K);
          }
        }
      }
      if (calls.empty()) {
        return;
      }
      for (CallInst *K : calls) {
        InlineFunctionInfo IFI;
        InlineFunction(*K, IFI);
      }
    }
    report_fatal_error("thread-coro: recursion");
  }

  static void inlineSleepers(Function &F) {
    SmallVector<CallInst *, 4> calls;
    for (Instruction &I : instructions(F)) {
      if (auto *K = dyn_cast<CallInst>(&I)) {
        if (Function *G = K->getCalledFunction()) {
          if (G != &F && !G->isDeclaration() && any_of(instructions(*G), [](Instruction &J) {
                auto *L = dyn_cast<CallInst>(&J);
                return L && sleeps(*L);
              })) {
            calls.push_back(K);
          }
        }
      }
    }
    for (CallInst *K : calls) {
      InlineFunctionInfo IFI;
      InlineFunction(*K, IFI);
    }
  }

  static unsigned convert(Function &F, bool deep = false) {
    if (deep) {
      inlineAll(F);
    } else {
      inlineSleepers(F);
    }
    Module &M = *F.getParent();
    LLVMContext &C = M.getContext();
    SmallVector<CallInst *, 4> waits;
    SmallVector<ReturnInst *, 4> rets;
    for (Instruction &I : instructions(F)) {
      if (auto *R = dyn_cast<ReturnInst>(&I)) {
        rets.push_back(R);
      }
      if (auto *K = dyn_cast<CallInst>(&I)) {
        if (deep ? blocks(*K) : sleeps(*K)) {
          waits.push_back(K);
        }
      }
    }
    if (waits.empty()) {
      return 0;
    }
    Type *I32 = Type::getInt32Ty(C), *I1 = Type::getInt1Ty(C), *V = Type::getVoidTy(C);
    PointerType *P = PointerType::getUnqual(C);
    Constant *Null = ConstantPointerNull::get(P);
    auto fn = [&](Intrinsic::ID id, ArrayRef<Type *> T = {}) { return Intrinsic::getDeclaration(&M, id, T); };
    F.setPresplitCoroutine();
    F.removeFnAttr(Attribute::NoReturn);

    // entry: the allocas stay in the entry block, before coro.begin
    IRBuilder<> B(&*F.getEntryBlock().getFirstNonPHIOrDbgOrAlloca());
    CallInst *Id = B.CreateCall(fn(Intrinsic::coro_id), {B.getInt32(0), Null, Null, Null});
    Value *Mem = B.CreateCall(M.getOrInsertFunction("malloc", P, I32),
                              {B.CreateCall(fn(Intrinsic::coro_size, {I32}))});
    CallInst *Hdl = B.CreateCall(fn(Intrinsic::coro_begin), {Id, Mem});
    B.CreateCall(M.getOrInsertFunction("reflashed_coro_begin", V, P), {Hdl});

    // the way out: free the frame (when finished or destroyed), and the return to whoever started or resumed
    // it
    BasicBlock *Clean = BasicBlock::Create(C, "coro.clean", &F), *Out = BasicBlock::Create(C, "coro.out", &F);
    B.SetInsertPoint(Clean);
    B.CreateCall(M.getOrInsertFunction("free", V, P), {B.CreateCall(fn(Intrinsic::coro_free), {Id, Hdl})});
    B.CreateBr(Out);
    B.SetInsertPoint(Out);
    B.CreateCall(fn(Intrinsic::coro_end), {Hdl, B.getFalse(), ConstantTokenNone::get(C)});
    B.CreateRetVoid();
    for (ReturnInst *R : rets) {
      B.SetInsertPoint(R);
      B.CreateCall(M.getOrInsertFunction("reflashed_coro_done", V));
      B.CreateBr(Clean);
      R->eraseFromParent();
    }
    for (CallInst *K : waits) {
      if (connects(*K) || receives(*K) || reads(*K)) {
        BasicBlock *Head = K->getParent(), *Next = SplitBlock(Head, K);
        Head->getTerminator()->eraseFromParent();
        BasicBlock *Hold = BasicBlock::Create(C, "coro.hold", &F, Next);
        B.SetInsertPoint(Head);
        Value *W = reads(*K) ? B.CreateCall(M.getOrInsertFunction("reflashed_http_wait_read", I1, P),
                                            {K->getArgOperand(0)})
                   : receives(*K)
                       ? B.CreateCall(M.getOrInsertFunction("reflashed_sock_wait_recv", I1, P),
                                      {K->getArgOperand(0)})
                       : B.CreateCall(M.getOrInsertFunction("reflashed_sock_wait_connect", I1, P, P, I32, I1),
                                      {K->getArgOperand(0), K->getArgOperand(1), K->getArgOperand(2),
                                       B.getInt1(named(*K, "_ZN11CTSSLSocket10ConnectSSLEPKcib"))});
        B.CreateCondBr(W, Hold, Next);
        B.SetInsertPoint(Hold);
        SwitchInst *Sw = B.CreateSwitch(
            B.CreateCall(fn(Intrinsic::coro_suspend), {ConstantTokenNone::get(C), B.getFalse()}), Out, 2);
        Sw->addCase(B.getInt8(0), Next);
        Sw->addCase(B.getInt8(1), Clean);
        continue;
      }
      bool wait = K->arg_size() == 2;
      BasicBlock *Head = K->getParent(), *Next = SplitBlock(Head, K->getNextNode());
      Head->getTerminator()->eraseFromParent();
      B.SetInsertPoint(K);
      B.CreateCall(M.getOrInsertFunction("reflashed_coro_wait", V, P, I32),
                   {wait ? K->getArgOperand(0) : Null,
                    K->arg_empty() ? (Value *)B.getInt32(0) : K->getArgOperand(wait ? 1 : 0)});
      BasicBlock *Go = BasicBlock::Create(C, "coro.go", &F, Next);
      B.SetInsertPoint(Head);
      Value *S = B.CreateCall(fn(Intrinsic::coro_suspend), {ConstantTokenNone::get(C), B.getFalse()});
      SwitchInst *Sw = B.CreateSwitch(S, Out, 2);
      Sw->addCase(B.getInt8(0), Go);
      Sw->addCase(B.getInt8(1), Clean);
      B.SetInsertPoint(Go);
      if (wait) {
        K->replaceAllUsesWith(B.CreateCall(M.getOrInsertFunction("reflashed_coro_woken", I1)));
      }
      B.CreateBr(Next);
      K->eraseFromParent();
    }
    return waits.size();
  }

  PreservedAnalyses run(Module &M, ModuleAnalysisManager &) {
    for (const char *n : Threads) {
      if (Function *F = M.getFunction(n)) {
        if (!F->isDeclaration()) {
          errs() << "thread-coro: " << n << " waits=" << convert(*F) << "\n";
        }
      }
    }
    for (const char *n : DeepThreads) {
      if (Function *F = M.getFunction(n)) {
        if (!F->isDeclaration()) {
          errs() << "thread-coro: " << n << " waits=" << convert(*F, true) << "\n";
        }
      }
    }
    return PreservedAnalyses::none();
  }
};
}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "ThreadCoro", "0.1", [](PassBuilder &PB) {
            PB.registerPipelineParsingCallback(
                [](StringRef N, ModulePassManager &MPM, ArrayRef<PassBuilder::PipelineElement>) {
                  if (N == "thread-coro") {
                    MPM.addPass(ThreadCoro());
                    return true;
                  }
                  return false;
                });
          }};
}
