//===- MultithreadingTest.cpp - Unit tests for llubi multithreading -------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Unit tests for cooperative single-host-thread multithreading
// (pthread_create/pthread_join), callback ordering, and seed-controlled
// scheduling in llubi.
//
//===----------------------------------------------------------------------===//

#include "llvm/ADT/STLExtras.h"
#include "llvm/AsmParser/Parser.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/UBAwareInterpreter/Context.h"
#include "llvm/UBAwareInterpreter/ExecutorBase.h"
#include "gtest/gtest.h"
#include <limits>
#include <string>
#include <vector>

using namespace llvm;
using namespace llvm::ubi;

namespace {

/// EventHandler implementation that records function/call/store lifecycle
/// events and diagnostics for verifying cooperative scheduling behavior.
struct RecordingEventHandler : public EventHandler {
  std::vector<std::string> Events;
  std::vector<std::string> Errors;
  std::vector<std::string> ImmediateUBs;
  unsigned UnrecognizedCount = 0;
  bool InterceptExternal = false;
  StringRef ReturnFalseOnEntry;
  StringRef ReturnFalseOnExit;

  bool onFunctionEntry(Function &F, ArrayRef<AnyValue> Args,
                       CallBase *CallSite) override {
    Events.push_back(("enter:" + F.getName()).str());
    return ReturnFalseOnEntry.empty() || F.getName() != ReturnFalseOnEntry;
  }

  std::optional<AnyValue> onExternalCall(Function &Callee, CallBase &CB,
                                         ArrayRef<AnyValue> Args,
                                         ExecutorBase &Exec) override {
    Events.push_back(("ext:" + Callee.getName()).str());
    if (InterceptExternal)
      return AnyValue(APInt(32, 0));
    return std::nullopt;
  }

  bool onInstructionExecuted(Instruction &I, const AnyValue &Result) override {
    if (auto *CB = dyn_cast<CallBase>(&I)) {
      if (Function *F = CB->getCalledFunction())
        Events.push_back(("inst-call:" + F->getName()).str());
    } else if (auto *SI = dyn_cast<StoreInst>(&I)) {
      if (const Function *F = SI->getFunction())
        Events.push_back(("store:" + F->getName()).str());
    }
    return true;
  }

  bool onFunctionExit(Function &F, const AnyValue &RetVal) override {
    Events.push_back(("exit:" + F.getName()).str());
    return ReturnFalseOnExit.empty() || F.getName() != ReturnFalseOnExit;
  }

  void onError(StringRef Msg) override { Errors.emplace_back(Msg); }

  void onImmediateUB(StringRef Msg) override { ImmediateUBs.emplace_back(Msg); }

  void onUnrecognizedInstruction(Instruction &I) override {
    ++UnrecognizedCount;
  }
};

struct RunResult {
  ProgramExitInfo ExitInfo{ProgramExitInfo::ProgramExitKind::Failed, 0};
  AnyValue RetVal;
  RecordingEventHandler Handler;
  bool InitSucceeded = false;
};

static RunResult runIR(StringRef IR, uint32_t MaxSteps = 100,
                       bool InterceptExternal = false,
                       bool Deterministic = false, uint32_t Seed = 0,
                       double PreemptionRate = 0.25) {
  LLVMContext LLVMCtx;
  SMDiagnostic Err;
  std::unique_ptr<Module> M = parseAssemblyString(IR, Err, LLVMCtx);
  EXPECT_NE(M, nullptr) << Err.getMessage();

  Context Ctx(*M, /*ParserContext=*/nullptr);
  Ctx.setMemoryLimit(std::numeric_limits<uint32_t>::max());
  Ctx.setMaxSteps(MaxSteps);
  Ctx.setDeterministic(Deterministic);
  Ctx.reseed(Seed);
  Ctx.setPreemptionRate(PreemptionRate);

  RunResult Res;
  Res.Handler.InterceptExternal = InterceptExternal;
  Res.InitSucceeded = Ctx.initGlobalValues();
  if (!Res.InitSucceeded)
    return Res;

  Function *MainFn = M->getFunction("main");
  EXPECT_NE(MainFn, nullptr);
  Res.ExitInfo = Ctx.runFunction(*MainFn, {}, Res.RetVal, Res.Handler);
  return Res;
}

static ptrdiff_t findEvent(const std::vector<std::string> &Events,
                           StringRef Target) {
  auto It = llvm::find(Events, Target);
  return It == Events.end() ? -1 : It - Events.begin();
}

TEST(UBAwareInterpreterMultithreadingTest, JoinAfterChildExitCallbacks) {
  // T1 finishes before T0 calls pthread_join under deterministic round-robin,
  // so both onExternalCall(pthread_join) and
  // onInstructionExecuted(pthread_join) occur after T1 exits, each exactly
  // once.
  const char *IR = R"(
    target triple = "x86_64-unknown-linux-gnu"
    declare i32 @pthread_create(ptr, ptr, ptr, ptr)
    declare i32 @pthread_join(i64, ptr)
    @x = global i32 0, align 4

    define ptr @put(ptr %p) {
      store i32 42, ptr %p, align 4
      ret ptr null
    }

    define i32 @main() {
      %slot1 = alloca i64, align 8
      %c1 = call i32 @pthread_create(ptr %slot1, ptr null, ptr @put, ptr @x)
      %id1 = load i64, ptr %slot1, align 8
      %j1 = call i32 @pthread_join(i64 %id1, ptr null)
      %v = load i32, ptr @x, align 4
      %bad = icmp ne i32 %v, 42
      %rc = zext i1 %bad to i32
      ret i32 %rc
    }
  )";

  RunResult Res = runIR(IR, /*MaxSteps=*/10, /*InterceptExternal=*/false,
                        /*Deterministic=*/true);
  ASSERT_TRUE(Res.InitSucceeded);
  EXPECT_EQ(Res.ExitInfo.Kind, ProgramExitInfo::ProgramExitKind::Returned);
  EXPECT_TRUE(Res.Handler.Errors.empty());
  EXPECT_EQ(Res.RetVal.asInteger().getZExtValue(), 0u);

  EXPECT_EQ(llvm::count(Res.Handler.Events, "ext:pthread_join"), 1);
  EXPECT_EQ(llvm::count(Res.Handler.Events, "inst-call:pthread_join"), 1);

  ptrdiff_t ChildStore = findEvent(Res.Handler.Events, "store:put");
  ptrdiff_t ChildExit = findEvent(Res.Handler.Events, "exit:put");
  ptrdiff_t JoinExt = findEvent(Res.Handler.Events, "ext:pthread_join");
  ptrdiff_t JoinDone = findEvent(Res.Handler.Events, "inst-call:pthread_join");
  ASSERT_GE(ChildStore, 0);
  ASSERT_GE(ChildExit, 0);
  ASSERT_GE(JoinExt, 0);
  ASSERT_GE(JoinDone, 0);
  EXPECT_LT(ChildStore, ChildExit);
  EXPECT_LT(ChildExit, JoinExt);
  EXPECT_LT(JoinExt, JoinDone);
}

TEST(UBAwareInterpreterMultithreadingTest, JoinBlockingAndResumeCallbacks) {
  // T0 blocks in pthread_join before T1 stores in @publish.
  // onExternalCall(pthread_join) must fire once before T1's store, and
  // onInstructionExecuted(pthread_join) must fire once after T1 exits @put.
  const char *IR = R"(
    target triple = "x86_64-unknown-linux-gnu"
    declare i32 @pthread_create(ptr, ptr, ptr, ptr)
    declare i32 @pthread_join(i64, ptr)
    @x = global i32 0, align 4

    define void @publish(ptr %p) {
      store i32 42, ptr %p, align 4
      ret void
    }

    define ptr @put(ptr %p) {
      %q = getelementptr i8, ptr %p, i64 0
      call void @publish(ptr %q)
      ret ptr null
    }

    define i32 @main() {
      %slot1 = alloca i64, align 8
      %c1 = call i32 @pthread_create(ptr %slot1, ptr null, ptr @put, ptr @x)
      %id1 = load i64, ptr %slot1, align 8
      %j1 = call i32 @pthread_join(i64 %id1, ptr null)
      %v = load i32, ptr @x, align 4
      %bad = icmp ne i32 %v, 42
      %rc = zext i1 %bad to i32
      ret i32 %rc
    }
  )";

  RunResult Res = runIR(IR, /*MaxSteps=*/13, /*InterceptExternal=*/false,
                        /*Deterministic=*/true);
  ASSERT_TRUE(Res.InitSucceeded);
  EXPECT_EQ(Res.ExitInfo.Kind, ProgramExitInfo::ProgramExitKind::Returned);
  EXPECT_TRUE(Res.Handler.Errors.empty());
  EXPECT_EQ(Res.RetVal.asInteger().getZExtValue(), 0u);

  EXPECT_EQ(llvm::count(Res.Handler.Events, "ext:pthread_join"), 1);
  EXPECT_EQ(llvm::count(Res.Handler.Events, "inst-call:pthread_join"), 1);

  ptrdiff_t JoinExt = findEvent(Res.Handler.Events, "ext:pthread_join");
  ptrdiff_t ChildStore = findEvent(Res.Handler.Events, "store:publish");
  ptrdiff_t ChildExit = findEvent(Res.Handler.Events, "exit:put");
  ptrdiff_t JoinDone = findEvent(Res.Handler.Events, "inst-call:pthread_join");
  ASSERT_GE(JoinExt, 0);
  ASSERT_GE(ChildStore, 0);
  ASSERT_GE(ChildExit, 0);
  ASSERT_GE(JoinDone, 0);
  EXPECT_LT(JoinExt, ChildStore);
  EXPECT_LT(ChildStore, ChildExit);
  EXPECT_LT(ChildExit, JoinDone);
}

TEST(UBAwareInterpreterMultithreadingTest, MultiBlockingJoinCallbacks) {
  // Both sequential joins must block before their respective worker exits and
  // complete once after exit.
  const char *IR = R"(
    target triple = "x86_64-unknown-linux-gnu"
    declare i32 @pthread_create(ptr, ptr, ptr, ptr)
    declare i32 @pthread_join(i64, ptr)
    @a = global i32 0, align 4
    @b = global i32 0, align 4

    define void @write_val(ptr %p, i32 %v) {
      store i32 %v, ptr %p, align 4
      ret void
    }

    define ptr @worker_a(ptr %p) {
      %q = getelementptr i8, ptr %p, i64 0
      call void @write_val(ptr %q, i32 10)
      ret ptr null
    }

    define ptr @worker_b(ptr %p) {
      %q1 = getelementptr i8, ptr %p, i64 0
      %q2 = getelementptr i8, ptr %q1, i64 0
      %q3 = getelementptr i8, ptr %q2, i64 0
      call void @write_val(ptr %q3, i32 20)
      ret ptr null
    }

    define i32 @main() {
      %s1 = alloca i64, align 8
      %s2 = alloca i64, align 8
      %c1 = call i32 @pthread_create(ptr %s1, ptr null, ptr @worker_a, ptr @a)
      %c2 = call i32 @pthread_create(ptr %s2, ptr null, ptr @worker_b, ptr @b)
      %id1 = load i64, ptr %s1, align 8
      %j1 = call i32 @pthread_join(i64 %id1, ptr null)
      %id2 = load i64, ptr %s2, align 8
      %j2 = call i32 @pthread_join(i64 %id2, ptr null)
      %va = load i32, ptr @a, align 4
      %vb = load i32, ptr @b, align 4
      %sum = add i32 %va, %vb
      %bad = icmp ne i32 %sum, 30
      %rc = zext i1 %bad to i32
      ret i32 %rc
    }
  )";

  RunResult Res = runIR(IR, /*MaxSteps=*/100, /*InterceptExternal=*/false,
                        /*Deterministic=*/true);
  ASSERT_TRUE(Res.InitSucceeded);
  EXPECT_EQ(Res.ExitInfo.Kind, ProgramExitInfo::ProgramExitKind::Returned);
  EXPECT_EQ(Res.RetVal.asInteger().getZExtValue(), 0u);

  std::vector<ptrdiff_t> JoinExts;
  std::vector<ptrdiff_t> JoinDones;
  for (size_t I = 0, E = Res.Handler.Events.size(); I != E; ++I) {
    if (Res.Handler.Events[I] == "ext:pthread_join")
      JoinExts.push_back(static_cast<ptrdiff_t>(I));
    else if (Res.Handler.Events[I] == "inst-call:pthread_join")
      JoinDones.push_back(static_cast<ptrdiff_t>(I));
  }
  ASSERT_EQ(JoinExts.size(), 2u);
  ASSERT_EQ(JoinDones.size(), 2u);

  ptrdiff_t ExitA = findEvent(Res.Handler.Events, "exit:worker_a");
  ptrdiff_t ExitB = findEvent(Res.Handler.Events, "exit:worker_b");
  ASSERT_GE(ExitA, 0);
  ASSERT_GE(ExitB, 0);
  EXPECT_LT(JoinExts[0], ExitA);
  EXPECT_LT(ExitA, JoinDones[0]);
  EXPECT_LT(JoinExts[1], ExitB);
  EXPECT_LT(ExitB, JoinDones[1]);
}

TEST(UBAwareInterpreterMultithreadingTest,
     EntryAndExitFalseCallbacksKeepReturned) {
  // Returning false from onFunctionEntry/onFunctionExit does not force a
  // failure exit status, preserving default interpreter callback semantics.
  const char *IR = R"(
    target triple = "x86_64-unknown-linux-gnu"
    define i32 @main() {
      ret i32 0
    }
  )";

  LLVMContext LLVMCtx;
  SMDiagnostic Err;
  std::unique_ptr<Module> M = parseAssemblyString(IR, Err, LLVMCtx);
  ASSERT_NE(M, nullptr) << Err.getMessage();

  Context Ctx(*M, /*ParserContext=*/nullptr);
  Ctx.setMemoryLimit(std::numeric_limits<uint32_t>::max());
  ASSERT_TRUE(Ctx.initGlobalValues());
  Function *MainFn = M->getFunction("main");
  ASSERT_NE(MainFn, nullptr);

  {
    RecordingEventHandler Handler;
    Handler.ReturnFalseOnEntry = "main";
    AnyValue RetVal;
    ProgramExitInfo Info = Ctx.runFunction(*MainFn, {}, RetVal, Handler);
    EXPECT_EQ(Info.Kind, ProgramExitInfo::ProgramExitKind::Returned);
    EXPECT_EQ(RetVal.asInteger().getZExtValue(), 0u);
  }
  {
    RecordingEventHandler Handler;
    Handler.ReturnFalseOnExit = "main";
    AnyValue RetVal;
    ProgramExitInfo Info = Ctx.runFunction(*MainFn, {}, RetVal, Handler);
    EXPECT_EQ(Info.Kind, ProgramExitInfo::ProgramExitKind::Returned);
    EXPECT_EQ(RetVal.asInteger().getZExtValue(), 0u);
  }
}

TEST(UBAwareInterpreterMultithreadingTest, SeedControlledRandomizedScheduling) {
  // Two worker threads write distinct values to @x. Without race checking,
  // execution completes normally: a fixed seed reproduces identical traces and
  // return values, varying seeds observe both final values (1 and 2), and
  // --deterministic keeps execution invariant across seeds.
  const char *IR = R"(
    target triple = "x86_64-unknown-linux-gnu"
    declare i32 @pthread_create(ptr, ptr, ptr, ptr)
    declare i32 @pthread_join(i64, ptr)
    @x = global i32 0, align 4

    define ptr @w1(ptr %p) {
      %a = add i32 0, 1
      store i32 %a, ptr %p, align 4
      ret ptr null
    }

    define ptr @w2(ptr %p) {
      %b = add i32 1, 1
      store i32 %b, ptr %p, align 4
      ret ptr null
    }

    define i32 @main() {
      %s1 = alloca i64, align 8
      %s2 = alloca i64, align 8
      %c1 = call i32 @pthread_create(ptr %s1, ptr null, ptr @w1, ptr @x)
      %c2 = call i32 @pthread_create(ptr %s2, ptr null, ptr @w2, ptr @x)
      %id1 = load i64, ptr %s1, align 8
      %id2 = load i64, ptr %s2, align 8
      %j1 = call i32 @pthread_join(i64 %id1, ptr null)
      %j2 = call i32 @pthread_join(i64 %id2, ptr null)
      %v = load i32, ptr @x, align 4
      ret i32 %v
    }
  )";

  RunResult Seed0A = runIR(IR, /*MaxSteps=*/100, /*InterceptExternal=*/false,
                           /*Deterministic=*/false, /*Seed=*/0);
  RunResult Seed0B = runIR(IR, /*MaxSteps=*/100, /*InterceptExternal=*/false,
                           /*Deterministic=*/false, /*Seed=*/0);
  ASSERT_TRUE(Seed0A.InitSucceeded);
  ASSERT_EQ(Seed0A.ExitInfo.Kind, ProgramExitInfo::ProgramExitKind::Returned);
  EXPECT_EQ(Seed0A.Handler.Events, Seed0B.Handler.Events);
  EXPECT_EQ(Seed0A.RetVal.asInteger().getZExtValue(),
            Seed0B.RetVal.asInteger().getZExtValue());

  bool Saw1 = false;
  bool Saw2 = false;
  for (uint32_t Seed = 0; Seed < 32; ++Seed) {
    RunResult Res = runIR(IR, /*MaxSteps=*/100, /*InterceptExternal=*/false,
                          /*Deterministic=*/false, Seed);
    ASSERT_TRUE(Res.InitSucceeded);
    ASSERT_EQ(Res.ExitInfo.Kind, ProgramExitInfo::ProgramExitKind::Returned);
    uint64_t Val = Res.RetVal.asInteger().getZExtValue();
    if (Val == 1)
      Saw1 = true;
    else if (Val == 2)
      Saw2 = true;
  }
  EXPECT_TRUE(Saw1);
  EXPECT_TRUE(Saw2);

  RunResult Det0 = runIR(IR, /*MaxSteps=*/100, /*InterceptExternal=*/false,
                         /*Deterministic=*/true, /*Seed=*/0);
  RunResult Det42 = runIR(IR, /*MaxSteps=*/100, /*InterceptExternal=*/false,
                          /*Deterministic=*/true, /*Seed=*/42);
  EXPECT_EQ(Det0.Handler.Events, Det42.Handler.Events);
  EXPECT_EQ(Det0.RetVal.asInteger().getZExtValue(),
            Det42.RetVal.asInteger().getZExtValue());
}

TEST(UBAwareInterpreterMultithreadingTest,
     CustomExternalCallAndNoBuiltinPriority) {
  // EventHandler::onExternalCall takes priority over built-in pthread handling,
  // and nobuiltin disables built-in pthread recognition.
  const char *CreateIR = R"(
    target triple = "x86_64-unknown-linux-gnu"
    declare i32 @pthread_create(ptr, ptr, ptr, ptr)
    define ptr @worker(ptr %p) {
      store i32 1, ptr %p, align 4
      ret ptr null
    }
    define i32 @main() {
      %slot = alloca i64, align 8
      %rc = call i32 @pthread_create(ptr %slot, ptr null, ptr @worker, ptr null)
      ret i32 %rc
    }
  )";

  RunResult Intercepted =
      runIR(CreateIR, /*MaxSteps=*/100, /*InterceptExternal=*/true);
  ASSERT_TRUE(Intercepted.InitSucceeded);
  EXPECT_EQ(Intercepted.ExitInfo.Kind,
            ProgramExitInfo::ProgramExitKind::Returned);
  EXPECT_EQ(llvm::count(Intercepted.Handler.Events, "enter:worker"), 0);

  const char *NoBuiltinIR = R"(
    target triple = "x86_64-unknown-linux-gnu"
    declare i32 @pthread_create(ptr, ptr, ptr, ptr) nobuiltin
    define ptr @worker(ptr %p) {
      ret ptr null
    }
    define i32 @main() {
      %slot = alloca i64, align 8
      %rc = call i32 @pthread_create(ptr %slot, ptr null, ptr @worker, ptr null)
      ret i32 %rc
    }
  )";

  RunResult NoBuiltinRes =
      runIR(NoBuiltinIR, /*MaxSteps=*/100, /*InterceptExternal=*/false);
  ASSERT_TRUE(NoBuiltinRes.InitSucceeded);
  EXPECT_EQ(NoBuiltinRes.ExitInfo.Kind,
            ProgramExitInfo::ProgramExitKind::Failed);
  EXPECT_EQ(NoBuiltinRes.Handler.UnrecognizedCount, 1u);
}

TEST(UBAwareInterpreterMultithreadingTest,
     ChildRootReturnDereferenceableChecksAfterStackDealloc) {
  // Returning a pointer to a local stack variable from a dereferenceable(4)
  // thread entry function must report Immediate UB after stack deallocation.
  const char *IR = R"(
    target triple = "x86_64-unknown-linux-gnu"
    declare i32 @pthread_create(ptr, ptr, ptr, ptr)
    declare i32 @pthread_join(i64, ptr)

    define dereferenceable(4) ptr @work(ptr %arg) {
      %local = alloca i32, align 4
      store i32 42, ptr %local, align 4
      ret ptr %local
    }

    define i32 @main() {
      %slot = alloca i64, align 8
      %rc = call i32 @pthread_create(ptr %slot, ptr null, ptr @work, ptr null)
      %id = load i64, ptr %slot, align 8
      %rj = call i32 @pthread_join(i64 %id, ptr null)
      ret i32 %rj
    }
  )";

  RunResult Res = runIR(IR, /*MaxSteps=*/100, /*InterceptExternal=*/false,
                        /*Deterministic=*/true);
  ASSERT_TRUE(Res.InitSucceeded);
  EXPECT_EQ(Res.ExitInfo.Kind, ProgramExitInfo::ProgramExitKind::Failed);
  EXPECT_FALSE(Res.Handler.ImmediateUBs.empty());
}

TEST(UBAwareInterpreterMultithreadingTest,
     NestedCreateJoinInvokeAndTargetIndependentIR) {
  // Multithreading works without requiring a specific target triple, supports
  // signext return attributes, invoke of pthread_join, and nested
  // pthread_create/pthread_join from child threads.
  const char *IR = R"(
    declare signext i32 @pthread_create(ptr, ptr, ptr, ptr)
    declare signext i32 @pthread_join(i64, ptr)
    @x = global i32 0, align 4

    define ptr @leaf(ptr %p) {
      store i32 77, ptr %p, align 4
      ret ptr null
    }

    define ptr @middle(ptr %p) personality ptr null {
    entry:
      %s = alloca i64, align 8
      %c = call signext i32 @pthread_create(ptr %s, ptr null, ptr @leaf, ptr %p)
      %id = load i64, ptr %s, align 8
      %j = invoke signext i32 @pthread_join(i64 %id, ptr null)
              to label %normal unwind label %lpad
    normal:
      ret ptr null
    lpad:
      landingpad {} cleanup
      ret ptr null
    }

    define i32 @main() {
      %s = alloca i64, align 8
      %c = call signext i32 @pthread_create(ptr %s, ptr null, ptr @middle, ptr @x)
      %id = load i64, ptr %s, align 8
      %j = call signext i32 @pthread_join(i64 %id, ptr null)
      %v = load i32, ptr @x, align 4
      ret i32 %v
    }
  )";

  RunResult Res = runIR(IR, /*MaxSteps=*/200, /*InterceptExternal=*/false,
                        /*Deterministic=*/true);
  ASSERT_TRUE(Res.InitSucceeded);
  EXPECT_EQ(Res.ExitInfo.Kind, ProgramExitInfo::ProgramExitKind::Returned);
  EXPECT_TRUE(Res.Handler.Errors.empty());
  EXPECT_TRUE(Res.Handler.ImmediateUBs.empty());
  EXPECT_EQ(Res.RetVal.asInteger().getZExtValue(), 77u);
}

TEST(UBAwareInterpreterMultithreadingTest,
     PreemptionRateControlsBurstAndSwitching) {
  // With two multi-step workers:
  //   - PreemptionRate == 0.0 disables voluntary preemption: each runnable
  //     thread runs uninterrupted until it blocks or exits (so w1 completes
  //     entirely before w2 enters, invariant across seeds).
  //   - PreemptionRate == 1.0 preempts on every step whenever another thread is
  //     ready, so w1 and w2 must interleave (both enter before either exits).
  const char *IR = R"(
    target triple = "x86_64-unknown-linux-gnu"
    declare i32 @pthread_create(ptr, ptr, ptr, ptr)
    declare i32 @pthread_join(i64, ptr)
    @a = global i32 0, align 4
    @b = global i32 0, align 4

    define ptr @w1(ptr %p) {
      store i32 1, ptr %p, align 4
      store i32 2, ptr %p, align 4
      store i32 3, ptr %p, align 4
      ret ptr null
    }

    define ptr @w2(ptr %p) {
      store i32 10, ptr %p, align 4
      store i32 20, ptr %p, align 4
      store i32 30, ptr %p, align 4
      ret ptr null
    }

    define i32 @main() {
      %s1 = alloca i64, align 8
      %s2 = alloca i64, align 8
      %c1 = call i32 @pthread_create(ptr %s1, ptr null, ptr @w1, ptr @a)
      %c2 = call i32 @pthread_create(ptr %s2, ptr null, ptr @w2, ptr @b)
      %id1 = load i64, ptr %s1, align 8
      %id2 = load i64, ptr %s2, align 8
      %j1 = call i32 @pthread_join(i64 %id1, ptr null)
      %j2 = call i32 @pthread_join(i64 %id2, ptr null)
      ret i32 0
    }
  )";

  RunResult NoPreempt0 =
      runIR(IR, /*MaxSteps=*/200, /*InterceptExternal=*/false,
            /*Deterministic=*/false, /*Seed=*/0, /*PreemptionRate=*/0.0);
  RunResult NoPreempt7 =
      runIR(IR, /*MaxSteps=*/200, /*InterceptExternal=*/false,
            /*Deterministic=*/false, /*Seed=*/7, /*PreemptionRate=*/0.0);
  ASSERT_TRUE(NoPreempt0.InitSucceeded);
  EXPECT_EQ(NoPreempt0.ExitInfo.Kind,
            ProgramExitInfo::ProgramExitKind::Returned);
  EXPECT_EQ(NoPreempt0.Handler.Events, NoPreempt7.Handler.Events);
  ptrdiff_t Enter1 = findEvent(NoPreempt0.Handler.Events, "enter:w1");
  ptrdiff_t Exit1 = findEvent(NoPreempt0.Handler.Events, "exit:w1");
  ptrdiff_t Enter2 = findEvent(NoPreempt0.Handler.Events, "enter:w2");
  ptrdiff_t Exit2 = findEvent(NoPreempt0.Handler.Events, "exit:w2");
  ASSERT_GE(Enter1, 0);
  ASSERT_GE(Exit1, 0);
  ASSERT_GE(Enter2, 0);
  ASSERT_GE(Exit2, 0);
  EXPECT_LT(Exit1, Enter2);

  RunResult AlwaysPreempt =
      runIR(IR, /*MaxSteps=*/200, /*InterceptExternal=*/false,
            /*Deterministic=*/false, /*Seed=*/0, /*PreemptionRate=*/1.0);
  ASSERT_TRUE(AlwaysPreempt.InitSucceeded);
  EXPECT_EQ(AlwaysPreempt.ExitInfo.Kind,
            ProgramExitInfo::ProgramExitKind::Returned);
  ptrdiff_t AEnter1 = findEvent(AlwaysPreempt.Handler.Events, "enter:w1");
  ptrdiff_t AExit1 = findEvent(AlwaysPreempt.Handler.Events, "exit:w1");
  ptrdiff_t AEnter2 = findEvent(AlwaysPreempt.Handler.Events, "enter:w2");
  ptrdiff_t AExit2 = findEvent(AlwaysPreempt.Handler.Events, "exit:w2");
  ASSERT_GE(AEnter1, 0);
  ASSERT_GE(AExit1, 0);
  ASSERT_GE(AEnter2, 0);
  ASSERT_GE(AExit2, 0);
  EXPECT_LT(std::max(AEnter1, AEnter2), std::min(AExit1, AExit2));
}

} // namespace
