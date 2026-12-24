// Turns the player's background threads into coroutines, as the page has one thread.
//
// AIR's file, data feed and decode threads are loops that sleep in one place, at the top level of the thread
// function: TThreadWait::Wait or DoSleep. This pass marks those functions as LLVM switched-resume coroutines
// with a suspend point at each of these calls; LLVM's own coroutine passes (in default<O2>) split them.
//
//   call i1 Wait(w, ms)     ->  reflashed_coro_wait(w, ms); suspend; reflashed_coro_woken()
//   call void DoSleep(ms)   ->  reflashed_coro_wait(null, ms); suspend
//   ret                     ->  reflashed_coro_done(); free the frame; ret
//
// A helper that sleeps itself, as FileStream::FileThreadCommandReset, is inlined into the thread first.
//
// NetConnection's threads (RTMP) sleep further down, and wait inside CTSSLSocket's connect and receive
// (platform/system/player_sockets.c). There everything that may wait is inlined, DoYield is a DoSleep(0), and
// before connect and receive (and THttpPost::Read, for RTMP in HTTP):
//
//   if (reflashed_sock_wait_connect(s, host, port, secure) / reflashed_sock_wait_recv(s)) suspend
//
// platform/threads/background_threads.c keeps the list of coroutines and resumes them (word 0 of the frame is
// the resume function).
//
//   opt -load-pass-plugin=./ThreadCoro.so -passes=thread-coro in.ll -o out.ll
//
// Runs after freeze-layout and lowerinvoke.
#include "llvm/ADT/StringSet.h"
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

const char *const NetworkThreads[] = {"_ZN15NetConnectionIO18RunWriteThreadBodyEPv",
                                      "_ZN15NetConnectionIO17RunReadThreadBodyEPv"};

const char *const Wait = "_ZN11TThreadWait4WaitEj";
const char *const DoSleep = "_ZN11TThreadWait7DoSleepEi";
const char *const DoYield = "_ZN11TThreadWait7DoYieldEv";
const char *const Connect = "_ZN11CTSSLSocket7ConnectEPKcib";
const char *const ConnectSecurely = "_ZN11CTSSLSocket10ConnectSSLEPKcib";
const char *const Receive = "_ZN11CTSSLSocket7ReceiveEPci";
const char *const ReadHttp = "_ZN9THttpPost4ReadEPci";

StringRef calleeName(const CallInst &call) {
  const Function *callee = call.getCalledFunction();
  return callee ? callee->getName() : "";
}

bool isSleep(const CallInst &call) {
  StringRef name = calleeName(call);
  return name == Wait || name == DoSleep;
}

bool isNetworkWait(const CallInst &call) {
  StringRef name = calleeName(call);
  return name == Connect || name == ConnectSecurely || name == Receive || name == ReadHttp;
}

bool mayWait(const CallInst &call) {
  return isSleep(call) || isNetworkWait(call) || calleeName(call) == DoYield;
}

using CallTest = function_ref<bool(const CallInst &)>;

SmallVector<CallInst *, 16> findCalls(Function &function, CallTest isWanted) {
  SmallVector<CallInst *, 16> calls;
  for (Instruction &instruction : instructions(function)) {
    auto *call = dyn_cast<CallInst>(&instruction);
    if (call && isWanted(*call)) {
      calls.push_back(call);
    }
  }
  return calls;
}

void inlineCalls(ArrayRef<CallInst *> calls) {
  for (CallInst *call : calls) {
    InlineFunctionInfo info;
    InlineFunction(*call, info);
  }
}

// The functions that sleep themselves
void inlineSleepers(Function &thread) {
  inlineCalls(findCalls(thread, [&](const CallInst &call) {
    Function *callee = call.getCalledFunction();
    return callee && callee != &thread && !callee->isDeclaration() && !findCalls(*callee, isSleep).empty();
  }));
}

bool waitsSomewhere(Function *function, SmallPtrSetImpl<Function *> &seen) {
  if (!function || function->isDeclaration() || !seen.insert(function).second) {
    return false;
  }
  return any_of(instructions(*function), [&](const Instruction &instruction) {
    auto *call = dyn_cast<CallInst>(&instruction);
    return call && (mayWait(*call) || waitsSomewhere(call->getCalledFunction(), seen));
  });
}

// The functions that may wait, however far down
void inlineWaiters(Function &thread) {
  const int mostLevels = 12;
  for (int level = 0; level < mostLevels; level++) {
    auto calls = findCalls(thread, [](const CallInst &call) {
      SmallPtrSet<Function *, 16> seen;
      return waitsSomewhere(call.getCalledFunction(), seen);
    });
    if (calls.empty()) {
      return;
    }
    inlineCalls(calls);
  }
  report_fatal_error("thread-coro: recursion");
}

class CoroutineBuilder {
public:
  explicit CoroutineBuilder(Function &thread)
      : thread(thread), module(*thread.getParent()), context(module.getContext()), builder(context) {}

  void build(ArrayRef<CallInst *> waits) {
    SmallVector<ReturnInst *, 4> returns;
    for (Instruction &instruction : instructions(thread)) {
      if (auto *ret = dyn_cast<ReturnInst>(&instruction)) {
        returns.push_back(ret);
      }
    }
    thread.setPresplitCoroutine();
    thread.removeFnAttr(Attribute::NoReturn);
    begin();
    for (ReturnInst *ret : returns) {
      builder.SetInsertPoint(ret);
      callRuntime("reflashed_coro_done", voidType, {});
      builder.CreateBr(cleanup);
      ret->eraseFromParent();
    }
    for (CallInst *wait : waits) {
      if (isNetworkWait(*wait)) {
        suspendBefore(wait);
      } else {
        suspendInsteadOf(wait);
      }
    }
  }

private:
  CallInst *callIntrinsic(Intrinsic::ID id, ArrayRef<Value *> arguments, ArrayRef<Type *> types = {}) {
    return builder.CreateCall(Intrinsic::getDeclaration(&module, id, types), arguments);
  }

  CallInst *callRuntime(StringRef name, Type *result, ArrayRef<Value *> arguments) {
    SmallVector<Type *, 4> types;
    for (Value *argument : arguments) {
      types.push_back(argument->getType());
    }
    return builder.CreateCall(module.getOrInsertFunction(name, FunctionType::get(result, types, false)),
                              arguments);
  }

  void begin() {
    // the allocas stay in the entry block, before coro.begin
    builder.SetInsertPoint(&*thread.getEntryBlock().getFirstNonPHIOrDbgOrAlloca());
    Value *id = callIntrinsic(Intrinsic::coro_id, {builder.getInt32(0), null, null, null});
    Value *size = callIntrinsic(Intrinsic::coro_size, {}, {intType});
    Value *memory = callRuntime("malloc", pointerType, {size});
    Value *frame = callIntrinsic(Intrinsic::coro_begin, {id, memory});
    callRuntime("reflashed_coro_begin", voidType, {frame});

    // finished or destroyed
    cleanup = BasicBlock::Create(context, "coro.clean", &thread);
    // back to whoever started or resumed it
    exit = BasicBlock::Create(context, "coro.out", &thread);
    builder.SetInsertPoint(cleanup);
    callRuntime("free", voidType, {callIntrinsic(Intrinsic::coro_free, {id, frame})});
    builder.CreateBr(exit);
    builder.SetInsertPoint(exit);
    callIntrinsic(Intrinsic::coro_end, {frame, builder.getFalse(), noToken});
    builder.CreateRetVoid();
  }

  void suspend(BasicBlock *resumed) {
    Value *state = callIntrinsic(Intrinsic::coro_suspend, {noToken, builder.getFalse()});
    SwitchInst *next = builder.CreateSwitch(state, exit, 2);
    next->addCase(builder.getInt8(0), resumed);
    next->addCase(builder.getInt8(1), cleanup);
  }

  Value *askIfMustWait(CallInst *call) {
    StringRef name = calleeName(*call);
    Value *object = call->getArgOperand(0);
    if (name == ReadHttp) {
      return callRuntime("reflashed_http_wait_read", boolType, {object});
    }
    if (name == Receive) {
      return callRuntime("reflashed_sock_wait_recv", boolType, {object});
    }
    Value *host = call->getArgOperand(1), *port = call->getArgOperand(2);
    Value *isSecure = builder.getInt1(name == ConnectSecurely);
    return callRuntime("reflashed_sock_wait_connect", boolType, {object, host, port, isSecure});
  }

  void suspendBefore(CallInst *call) {
    BasicBlock *before = call->getParent(), *after = SplitBlock(before, call);
    before->getTerminator()->eraseFromParent();
    BasicBlock *hold = BasicBlock::Create(context, "coro.hold", &thread, after);
    builder.SetInsertPoint(before);
    builder.CreateCondBr(askIfMustWait(call), hold, after);
    builder.SetInsertPoint(hold);
    suspend(after);
  }

  void suspendInsteadOf(CallInst *call) {
    StringRef name = calleeName(*call);
    bool canBeWoken = name == Wait;
    Value *event = canBeWoken ? call->getArgOperand(0) : null;
    Value *milliseconds = name == DoYield ? builder.getInt32(0) : call->getArgOperand(canBeWoken ? 1 : 0);

    BasicBlock *before = call->getParent(), *after = SplitBlock(before, call->getNextNode());
    before->getTerminator()->eraseFromParent();
    BasicBlock *resumed = BasicBlock::Create(context, "coro.go", &thread, after);
    builder.SetInsertPoint(call);
    callRuntime("reflashed_coro_wait", voidType, {event, milliseconds});
    builder.SetInsertPoint(before);
    suspend(resumed);
    builder.SetInsertPoint(resumed);
    if (canBeWoken) {
      call->replaceAllUsesWith(callRuntime("reflashed_coro_woken", boolType, {}));
    }
    builder.CreateBr(after);
    call->eraseFromParent();
  }

  Function &thread;
  Module &module;
  LLVMContext &context;
  IRBuilder<> builder;
  Type *const voidType = Type::getVoidTy(context);
  Type *const boolType = Type::getInt1Ty(context);
  Type *const intType = Type::getInt32Ty(context);
  PointerType *const pointerType = PointerType::getUnqual(context);
  Value *const null = ConstantPointerNull::get(pointerType);
  Value *const noToken = ConstantTokenNone::get(context);
  BasicBlock *cleanup = nullptr, *exit = nullptr;
};

struct ThreadCoro : PassInfoMixin<ThreadCoro> {
  static void convert(Module &module, StringRef name, void (*inlineFirst)(Function &), CallTest isWait) {
    Function *thread = module.getFunction(name);
    if (!thread || thread->isDeclaration()) {
      return;
    }
    inlineFirst(*thread);
    auto waits = findCalls(*thread, isWait);
    if (!waits.empty()) {
      CoroutineBuilder(*thread).build(waits);
    }
    errs() << "thread-coro: " << name << " waits=" << waits.size() << "\n";
  }

  PreservedAnalyses run(Module &module, ModuleAnalysisManager &) {
    for (const char *name : Threads) {
      convert(module, name, inlineSleepers, isSleep);
    }
    for (const char *name : NetworkThreads) {
      convert(module, name, inlineWaiters, mayWait);
    }
    return PreservedAnalyses::none();
  }
};

}  // namespace

extern "C" LLVM_ATTRIBUTE_WEAK PassPluginLibraryInfo llvmGetPassPluginInfo() {
  return {LLVM_PLUGIN_API_VERSION, "ThreadCoro", "0.1", [](PassBuilder &builder) {
            builder.registerPipelineParsingCallback(
                [](StringRef name, ModulePassManager &manager, ArrayRef<PassBuilder::PipelineElement>) {
                  if (name != "thread-coro") {
                    return false;
                  }
                  manager.addPass(ThreadCoro());
                  return true;
                });
          }};
}
