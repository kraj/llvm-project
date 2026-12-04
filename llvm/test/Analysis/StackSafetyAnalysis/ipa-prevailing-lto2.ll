; REQUIRES: aarch64-registered-target

; Uses the current ThinLTO API (lto::LTO, via llvm-lto2). For the legacy one
; see ThinLTO/AArch64/stack-safety-cross-module-legacy-lto.ll.
;
; When a function has more than one definition, the accesses of the one that
; prevails are used, as it is the one that is used when linking. The thin link
; knows which one that is, but the backend, which checks the callers, only has
; the index, where the copies that do not prevail are available_externally.

; RUN: rm -rf %t && split-file %s %t
; RUN: opt -module-summary %t/caller.ll -o %t/caller.bc
; RUN: opt -module-summary %t/small.ll -o %t/small.bc
; RUN: opt -module-summary %t/big.ll -o %t/big.bc

; RUN: llvm-lto2 run %t/caller.bc %t/small.bc %t/big.bc -o %t/lto \
; RUN:  -stack-safety-print -stack-safety-run -thinlto-threads 1 -O0 \
; RUN:  -r %t/caller.bc,_CallDup,px -r %t/caller.bc,_Dup, \
; RUN:  -r %t/small.bc,_Dup,px -r %t/big.bc,_Dup,x \
; RUN:    2>&1 | FileCheck %s --check-prefix=SMALL

; RUN: llvm-lto2 run %t/caller.bc %t/small.bc %t/big.bc -o %t/lto \
; RUN:  -stack-safety-print -stack-safety-run -thinlto-threads 1 -O0 \
; RUN:  -r %t/caller.bc,_CallDup,px -r %t/caller.bc,_Dup, \
; RUN:  -r %t/small.bc,_Dup,x -r %t/big.bc,_Dup,px \
; RUN:    2>&1 | FileCheck %s --check-prefix=BIG

;--- caller.ll
target datalayout = "e-m:o-i64:64-i128:128-n32:64-S128"
target triple = "arm64-apple-macosx"

attributes #0 = { noinline sanitize_memtag "target-features"="+mte,+neon" }

declare void @Dup(ptr)

define void @CallDup() #0 {
; CHECK-LABEL: @CallDup dso_preemptable{{$}}
; SMALL: [1]: [0,1), @Dup(arg0, [0,1)){{$}}
; BIG: [1]: [0,8), @Dup(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @Dup(ptr %x)
  ret void
}

;--- small.ll
target datalayout = "e-m:o-i64:64-i128:128-n32:64-S128"
target triple = "arm64-apple-macosx"

attributes #0 = { noinline sanitize_memtag "target-features"="+mte,+neon" }

define linkonce_odr void @Dup(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}

;--- big.ll
target datalayout = "e-m:o-i64:64-i128:128-n32:64-S128"
target triple = "arm64-apple-macosx"

attributes #0 = { noinline sanitize_memtag "target-features"="+mte,+neon" }

define linkonce_odr void @Dup(ptr %p) #0 {
  store i64 0, ptr %p
  ret void
}
