; REQUIRES: aarch64-registered-target

; Uses the current ThinLTO API (lto::LTO, via llvm-lto2). The legacy one
; (ThinLTOCodeGenerator, via llvm-lto) is tested in
; ThinLTO/AArch64/stack-safety-cross-module-legacy-lto.ll.
;
; ThinLTO resolves which definition of a function prevails at link time. Once
; it is known, the parameter accesses in the summary of a callee in another
; module can be trusted whatever its original linkage.
;
; Each function here has one definition. For several see
; ipa-prevailing-lto2.ll.

; RUN: rm -rf %t && split-file %s %t
; RUN: opt -module-summary %t/caller.ll -o %t/caller.bc
; RUN: opt -module-summary %t/callee.ll -o %t/callee.bc
; RUN: llvm-lto2 run %t/caller.bc %t/callee.bc -o %t/lto \
; RUN:  -stack-safety-print -stack-safety-run -thinlto-threads 1 -O0 \
; RUN:  -r %t/caller.bc,_CallExact,px \
; RUN:  -r %t/caller.bc,_CallWeak,px \
; RUN:  -r %t/caller.bc,_CallLinkOnceODR,px \
; RUN:  -r %t/caller.bc,_CallWeakODR,px \
; RUN:  -r %t/caller.bc,_Exact, \
; RUN:  -r %t/caller.bc,_Weak, \
; RUN:  -r %t/caller.bc,_LinkOnceODR, \
; RUN:  -r %t/caller.bc,_WeakODR, \
; RUN:  -r %t/callee.bc,_Exact,px \
; RUN:  -r %t/callee.bc,_Weak,px \
; RUN:  -r %t/callee.bc,_LinkOnceODR,px \
; RUN:  -r %t/callee.bc,_WeakODR,px \
; RUN:    2>&1 | FileCheck %s

;--- caller.ll
target datalayout = "e-m:o-i64:64-i128:128-n32:64-S128"
target triple = "arm64-apple-macosx"

attributes #0 = { noinline sanitize_memtag "target-features"="+mte,+neon" }

declare void @Exact(ptr)
declare void @Weak(ptr)
declare void @LinkOnceODR(ptr)
declare void @WeakODR(ptr)

; The definition is used, even though it is not dso_local.
define void @CallExact() #0 {
; CHECK-LABEL: @CallExact dso_preemptable{{$}}
; CHECK: [1]: [0,1), @Exact(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @Exact(ptr %x)
  ret void
}

; So are the ones that can be replaced by another copy, as there is only one
; copy here, which prevails. For several copies see ipa-prevailing-lto2.ll.
define void @CallWeak() #0 {
; CHECK-LABEL: @CallWeak dso_preemptable{{$}}
; CHECK: [1]: [0,1), @Weak(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @Weak(ptr %x)
  ret void
}

define void @CallLinkOnceODR() #0 {
; CHECK-LABEL: @CallLinkOnceODR dso_preemptable{{$}}
; CHECK: [1]: [0,1), @LinkOnceODR(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @LinkOnceODR(ptr %x)
  ret void
}

define void @CallWeakODR() #0 {
; CHECK-LABEL: @CallWeakODR dso_preemptable{{$}}
; CHECK: [1]: [0,1), @WeakODR(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @WeakODR(ptr %x)
  ret void
}

;--- callee.ll
target datalayout = "e-m:o-i64:64-i128:128-n32:64-S128"
target triple = "arm64-apple-macosx"

attributes #0 = { noinline sanitize_memtag "target-features"="+mte,+neon" }

define void @Exact(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}

define weak void @Weak(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}

define linkonce_odr void @LinkOnceODR(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}

define weak_odr void @WeakODR(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}
