; REQUIRES: aarch64-registered-target

; Uses the current ThinLTO API (lto::LTO, via llvm-lto2). The legacy one
; (ThinLTOCodeGenerator, via llvm-lto) is tested in
; ThinLTO/AArch64/stack-safety-cross-module-legacy-lto.ll.
;
; Currently the parameter accesses in the summary of a callee in another module
; are only used if the summary says that the callee is dso_local, whatever its
; linkage. Clang does not set it for definitions on Mach-O, so the callees here
; are not used, unless they are explicitly dso_local.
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
; RUN:  -r %t/caller.bc,_CallExactLocal,px \
; RUN:  -r %t/caller.bc,_CallWeakLocal,px \
; RUN:  -r %t/caller.bc,_CallLinkOnceODRLocal,px \
; RUN:  -r %t/caller.bc,_CallWeakODRLocal,px \
; RUN:  -r %t/caller.bc,_ExactLocal, \
; RUN:  -r %t/caller.bc,_WeakLocal, \
; RUN:  -r %t/caller.bc,_LinkOnceODRLocal, \
; RUN:  -r %t/caller.bc,_WeakODRLocal, \
; RUN:  -r %t/callee.bc,_ExactLocal,px \
; RUN:  -r %t/callee.bc,_WeakLocal,px \
; RUN:  -r %t/callee.bc,_LinkOnceODRLocal,px \
; RUN:  -r %t/callee.bc,_WeakODRLocal,px \
; RUN:    2>&1 | FileCheck %s

; Calls through aliases, which can be weak, linkonce or ODR, and can point to
; other aliases.
; RUN: opt -module-summary %t/alias-caller.ll -o %t/alias-caller.bc
; RUN: opt -module-summary %t/alias-callee.ll -o %t/alias-callee.bc
; RUN: llvm-lto2 run %t/alias-caller.bc %t/alias-callee.bc -o %t/alias-lto \
; RUN:  -stack-safety-print -stack-safety-run -thinlto-threads 1 -O0 \
; RUN:  -r %t/alias-caller.bc,_CallExternalAlias,px \
; RUN:  -r %t/alias-caller.bc,_CallWeakAlias,px \
; RUN:  -r %t/alias-caller.bc,_CallLinkOnceAlias,px \
; RUN:  -r %t/alias-caller.bc,_CallLinkOnceODRAlias,px \
; RUN:  -r %t/alias-caller.bc,_CallWeakODRAlias,px \
; RUN:  -r %t/alias-caller.bc,_CallChainWeak,px \
; RUN:  -r %t/alias-caller.bc,_CallChainLinkOnceODR,px \
; RUN:  -r %t/alias-caller.bc,_CallChainExternal,px \
; RUN:  -r %t/alias-caller.bc,_CallLocalWeakAlias,px \
; RUN:  -r %t/alias-caller.bc,_CallLocalChain,px \
; RUN:  -r %t/alias-caller.bc,_ExternalAlias, \
; RUN:  -r %t/alias-caller.bc,_WeakAlias, \
; RUN:  -r %t/alias-caller.bc,_LinkOnceAlias, \
; RUN:  -r %t/alias-caller.bc,_LinkOnceODRAlias, \
; RUN:  -r %t/alias-caller.bc,_WeakODRAlias, \
; RUN:  -r %t/alias-caller.bc,_ChainWeak, \
; RUN:  -r %t/alias-caller.bc,_ChainLinkOnceODR, \
; RUN:  -r %t/alias-caller.bc,_ChainExternal, \
; RUN:  -r %t/alias-caller.bc,_LocalWeakAlias, \
; RUN:  -r %t/alias-caller.bc,_LocalChain, \
; RUN:  -r %t/alias-callee.bc,_ExternalAlias,px \
; RUN:  -r %t/alias-callee.bc,_WeakAlias,px \
; RUN:  -r %t/alias-callee.bc,_LinkOnceAlias,px \
; RUN:  -r %t/alias-callee.bc,_LinkOnceODRAlias,px \
; RUN:  -r %t/alias-callee.bc,_WeakODRAlias,px \
; RUN:  -r %t/alias-callee.bc,_ChainWeak,px \
; RUN:  -r %t/alias-callee.bc,_ChainLinkOnceODR,px \
; RUN:  -r %t/alias-callee.bc,_ChainExternal,px \
; RUN:  -r %t/alias-callee.bc,_LocalWeakAlias,px \
; RUN:  -r %t/alias-callee.bc,_LocalChain,px \
; RUN:  -r %t/alias-callee.bc,_AliasTarget,px \
; RUN:  -r %t/alias-callee.bc,_LocalAliasTarget,px \
; RUN:  -r %t/alias-callee.bc,_LocalExternalAlias,px \
; RUN:    2>&1 | FileCheck %s --check-prefix=ALIAS

; Functions that may be replaced for another reason than their linkage: noipa
; and nobuiltin functions, and functions that are not dso_local when the module
; has semantic interposition.
; RUN: opt -module-summary %t/attr-caller.ll -o %t/attr-caller.bc
; RUN: opt -module-summary %t/attr-callee.ll -o %t/attr-callee.bc
; RUN: opt -module-summary %t/si-callee.ll -o %t/si-callee.bc
; RUN: llvm-lto2 run %t/attr-caller.bc %t/attr-callee.bc %t/si-callee.bc \
; RUN:  -o %t/attr-lto \
; RUN:  -stack-safety-print -stack-safety-run -thinlto-threads 1 -O0 \
; RUN:  -r %t/attr-caller.bc,_CallNoIPA,px \
; RUN:  -r %t/attr-caller.bc,_CallNoIPALocal,px \
; RUN:  -r %t/attr-caller.bc,_CallNoBuiltin,px \
; RUN:  -r %t/attr-caller.bc,_CallNoBuiltinLocal,px \
; RUN:  -r %t/attr-caller.bc,_CallSemanticInterposition,px \
; RUN:  -r %t/attr-caller.bc,_CallSemanticInterpositionLocal,px \
; RUN:  -r %t/attr-caller.bc,_NoIPA, \
; RUN:  -r %t/attr-caller.bc,_NoIPALocal, \
; RUN:  -r %t/attr-caller.bc,_NoBuiltin, \
; RUN:  -r %t/attr-caller.bc,_NoBuiltinLocal, \
; RUN:  -r %t/attr-caller.bc,_SemanticInterposition, \
; RUN:  -r %t/attr-caller.bc,_SemanticInterpositionLocal, \
; RUN:  -r %t/attr-callee.bc,_NoIPA,px \
; RUN:  -r %t/attr-callee.bc,_NoIPALocal,px \
; RUN:  -r %t/attr-callee.bc,_NoBuiltin,px \
; RUN:  -r %t/attr-callee.bc,_NoBuiltinLocal,px \
; RUN:  -r %t/si-callee.bc,_SemanticInterposition,px \
; RUN:  -r %t/si-callee.bc,_SemanticInterpositionLocal,px \
; RUN:    2>&1 | FileCheck %s --check-prefix=ATTR

;--- caller.ll
target datalayout = "e-m:o-i64:64-i128:128-n32:64-S128"
target triple = "arm64-apple-macosx"

attributes #0 = { noinline sanitize_memtag "target-features"="+mte,+neon" }

declare void @Exact(ptr)
declare void @Weak(ptr)
declare void @LinkOnceODR(ptr)
declare void @WeakODR(ptr)
declare void @ExactLocal(ptr)
declare void @WeakLocal(ptr)
declare void @LinkOnceODRLocal(ptr)
declare void @WeakODRLocal(ptr)

; Not used, as the definition is not dso_local.
define void @CallExact() #0 {
; CHECK-LABEL: @CallExact dso_preemptable{{$}}
; CHECK: [1]: full-set, @Exact(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @Exact(ptr %x)
  ret void
}

; Nor are the ones that can be replaced by another copy, although there is only
; one copy here. For several copies see ipa-prevailing-lto2.ll.
define void @CallWeak() #0 {
; CHECK-LABEL: @CallWeak dso_preemptable{{$}}
; CHECK: [1]: full-set, @Weak(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @Weak(ptr %x)
  ret void
}

define void @CallLinkOnceODR() #0 {
; CHECK-LABEL: @CallLinkOnceODR dso_preemptable{{$}}
; CHECK: [1]: full-set, @LinkOnceODR(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @LinkOnceODR(ptr %x)
  ret void
}

define void @CallWeakODR() #0 {
; CHECK-LABEL: @CallWeakODR dso_preemptable{{$}}
; CHECK: [1]: full-set, @WeakODR(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @WeakODR(ptr %x)
  ret void
}

; The same with definitions that are dso_local.
define void @CallExactLocal() #0 {
; CHECK-LABEL: @CallExactLocal dso_preemptable{{$}}
; CHECK: [1]: [0,1), @ExactLocal(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @ExactLocal(ptr %x)
  ret void
}

define void @CallWeakLocal() #0 {
; CHECK-LABEL: @CallWeakLocal dso_preemptable{{$}}
; CHECK: [1]: [0,1), @WeakLocal(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @WeakLocal(ptr %x)
  ret void
}

define void @CallLinkOnceODRLocal() #0 {
; CHECK-LABEL: @CallLinkOnceODRLocal dso_preemptable{{$}}
; CHECK: [1]: [0,1), @LinkOnceODRLocal(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @LinkOnceODRLocal(ptr %x)
  ret void
}

define void @CallWeakODRLocal() #0 {
; CHECK-LABEL: @CallWeakODRLocal dso_preemptable{{$}}
; CHECK: [1]: [0,1), @WeakODRLocal(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @WeakODRLocal(ptr %x)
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

define dso_local void @ExactLocal(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}

define weak dso_local void @WeakLocal(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}

define linkonce_odr dso_local void @LinkOnceODRLocal(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}

define weak_odr dso_local void @WeakODRLocal(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}

;--- alias-caller.ll
target datalayout = "e-m:o-i64:64-i128:128-n32:64-S128"
target triple = "arm64-apple-macosx"

attributes #0 = { noinline sanitize_memtag "target-features"="+mte,+neon" }

declare void @ExternalAlias(ptr)
declare void @WeakAlias(ptr)
declare void @LinkOnceAlias(ptr)
declare void @LinkOnceODRAlias(ptr)
declare void @WeakODRAlias(ptr)
declare void @ChainWeak(ptr)
declare void @ChainLinkOnceODR(ptr)
declare void @ChainExternal(ptr)
declare void @LocalWeakAlias(ptr)
declare void @LocalChain(ptr)

define void @CallExternalAlias() #0 {
; ALIAS-LABEL: @CallExternalAlias dso_preemptable{{$}}
; ALIAS: [1]: full-set, @ExternalAlias(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @ExternalAlias(ptr %x)
  ret void
}

define void @CallWeakAlias() #0 {
; ALIAS-LABEL: @CallWeakAlias dso_preemptable{{$}}
; ALIAS: [1]: full-set, @WeakAlias(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @WeakAlias(ptr %x)
  ret void
}

define void @CallLinkOnceAlias() #0 {
; ALIAS-LABEL: @CallLinkOnceAlias dso_preemptable{{$}}
; ALIAS: [1]: full-set, @LinkOnceAlias(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @LinkOnceAlias(ptr %x)
  ret void
}

define void @CallLinkOnceODRAlias() #0 {
; ALIAS-LABEL: @CallLinkOnceODRAlias dso_preemptable{{$}}
; ALIAS: [1]: full-set, @LinkOnceODRAlias(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @LinkOnceODRAlias(ptr %x)
  ret void
}

define void @CallWeakODRAlias() #0 {
; ALIAS-LABEL: @CallWeakODRAlias dso_preemptable{{$}}
; ALIAS: [1]: full-set, @WeakODRAlias(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @WeakODRAlias(ptr %x)
  ret void
}

define void @CallChainWeak() #0 {
; ALIAS-LABEL: @CallChainWeak dso_preemptable{{$}}
; ALIAS: [1]: full-set, @ChainWeak(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @ChainWeak(ptr %x)
  ret void
}

define void @CallChainLinkOnceODR() #0 {
; ALIAS-LABEL: @CallChainLinkOnceODR dso_preemptable{{$}}
; ALIAS: [1]: full-set, @ChainLinkOnceODR(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @ChainLinkOnceODR(ptr %x)
  ret void
}

define void @CallChainExternal() #0 {
; ALIAS-LABEL: @CallChainExternal dso_preemptable{{$}}
; ALIAS: [1]: full-set, @ChainExternal(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @ChainExternal(ptr %x)
  ret void
}

define void @CallLocalWeakAlias() #0 {
; ALIAS-LABEL: @CallLocalWeakAlias dso_preemptable{{$}}
; ALIAS: [1]: [0,1), @LocalWeakAlias(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @LocalWeakAlias(ptr %x)
  ret void
}

define void @CallLocalChain() #0 {
; ALIAS-LABEL: @CallLocalChain dso_preemptable{{$}}
; ALIAS: [1]: [0,1), @LocalChain(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @LocalChain(ptr %x)
  ret void
}

;--- alias-callee.ll
target datalayout = "e-m:o-i64:64-i128:128-n32:64-S128"
target triple = "arm64-apple-macosx"

attributes #0 = { noinline sanitize_memtag "target-features"="+mte,+neon" }

; The function that is called through the aliases.
define void @AliasTarget(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}

@ExternalAlias = alias void (ptr), ptr @AliasTarget
@WeakAlias = weak alias void (ptr), ptr @AliasTarget
@LinkOnceAlias = linkonce alias void (ptr), ptr @AliasTarget
@LinkOnceODRAlias = linkonce_odr alias void (ptr), ptr @AliasTarget
@WeakODRAlias = weak_odr alias void (ptr), ptr @AliasTarget

; Chains of aliases, each alias with a different linkage than the one it points
; to. (An alias can not point to an interposable alias.)
@ChainWeak = weak alias void (ptr), ptr @ExternalAlias
@ChainLinkOnceODR = linkonce_odr alias void (ptr), ptr @WeakODRAlias
@ChainExternal = alias void (ptr), ptr @WeakODRAlias

; The same with dso_local definitions.
define dso_local void @LocalAliasTarget(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}

@LocalExternalAlias = dso_local alias void (ptr), ptr @LocalAliasTarget
@LocalWeakAlias = weak dso_local alias void (ptr), ptr @LocalAliasTarget
@LocalChain = weak dso_local alias void (ptr), ptr @LocalExternalAlias

;--- attr-caller.ll
target datalayout = "e-m:o-i64:64-i128:128-n32:64-S128"
target triple = "arm64-apple-macosx"

attributes #0 = { noinline sanitize_memtag "target-features"="+mte,+neon" }

declare void @NoIPA(ptr)
declare void @NoIPALocal(ptr)
declare void @NoBuiltin(ptr)
declare void @NoBuiltinLocal(ptr)
declare void @SemanticInterposition(ptr)
declare void @SemanticInterpositionLocal(ptr)

; Not used, as the definition is not dso_local.
define void @CallNoIPA() #0 {
; ATTR-LABEL: @CallNoIPA dso_preemptable{{$}}
; ATTR: [1]: full-set, @NoIPA(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @NoIPA(ptr %x)
  ret void
}

; Used, as the definition is dso_local, although the function is noipa.
define void @CallNoIPALocal() #0 {
; ATTR-LABEL: @CallNoIPALocal dso_preemptable{{$}}
; ATTR: [1]: [0,1), @NoIPALocal(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @NoIPALocal(ptr %x)
  ret void
}

; Not used, as the definition is not dso_local.
define void @CallNoBuiltin() #0 {
; ATTR-LABEL: @CallNoBuiltin dso_preemptable{{$}}
; ATTR: [1]: full-set, @NoBuiltin(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @NoBuiltin(ptr %x)
  ret void
}

; Used, as the definition is dso_local, although the function is nobuiltin.
define void @CallNoBuiltinLocal() #0 {
; ATTR-LABEL: @CallNoBuiltinLocal dso_preemptable{{$}}
; ATTR: [1]: [0,1), @NoBuiltinLocal(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @NoBuiltinLocal(ptr %x)
  ret void
}

; Not used, as the definition is not dso_local.
define void @CallSemanticInterposition() #0 {
; ATTR-LABEL: @CallSemanticInterposition dso_preemptable{{$}}
; ATTR: [1]: full-set, @SemanticInterposition(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @SemanticInterposition(ptr %x)
  ret void
}

; Used, as the definition is dso_local, so it cannot be interposed.
define void @CallSemanticInterpositionLocal() #0 {
; ATTR-LABEL: @CallSemanticInterpositionLocal dso_preemptable{{$}}
; ATTR: [1]: [0,1), @SemanticInterpositionLocal(arg0, [0,1)){{$}}
  %x = alloca i8
  call void @SemanticInterpositionLocal(ptr %x)
  ret void
}

;--- attr-callee.ll
target datalayout = "e-m:o-i64:64-i128:128-n32:64-S128"
target triple = "arm64-apple-macosx"

attributes #0 = { noinline sanitize_memtag "target-features"="+mte,+neon" }
attributes #1 = { noinline noipa sanitize_memtag "target-features"="+mte,+neon" }
attributes #2 = { noinline nobuiltin sanitize_memtag "target-features"="+mte,+neon" }

define void @NoIPA(ptr %p) #1 {
  store i8 0, ptr %p
  ret void
}

define dso_local void @NoIPALocal(ptr %p) #1 {
  store i8 0, ptr %p
  ret void
}

define void @NoBuiltin(ptr %p) #2 {
  store i8 0, ptr %p
  ret void
}

define dso_local void @NoBuiltinLocal(ptr %p) #2 {
  store i8 0, ptr %p
  ret void
}

;--- si-callee.ll
target datalayout = "e-m:o-i64:64-i128:128-n32:64-S128"
target triple = "arm64-apple-macosx"

attributes #0 = { noinline sanitize_memtag "target-features"="+mte,+neon" }

; The module flag that clang emits for -fsemantic-interposition.
!llvm.module.flags = !{!0}
!0 = !{i32 1, !"SemanticInterposition", i32 1}

define void @SemanticInterposition(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}

define dso_local void @SemanticInterpositionLocal(ptr %p) #0 {
  store i8 0, ptr %p
  ret void
}
