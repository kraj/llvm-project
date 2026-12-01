; RUN: mlir-translate -import-llvm %s | FileCheck %s

; A strictfp call site of a named intrinsic sets the op's `strictfp` attribute.

; CHECK-LABEL: llvm.func @strictfp_intrinsics(
define float @strictfp_intrinsics(float %x, ptr %dst, ptr %src, i64 %len) strictfp {
  ; CHECK: llvm.intr.fabs(%{{.*}}) strictfp : (f32) -> f32
  %1 = call float @llvm.fabs.f32(float %x) strictfp
  ; CHECK: "llvm.intr.memcpy"({{.*}}) <{isVolatile = false, strictfp}>
  call void @llvm.memcpy.p0.p0.i64(ptr %dst, ptr %src, i64 %len, i1 false) strictfp
  ; CHECK: llvm.intr.trap strictfp
  call void @llvm.trap() strictfp
  ; CHECK: llvm.intr.fabs(%{{.*}}) : (f32) -> f32
  %2 = call float @llvm.fabs.f32(float %1)
  ret float %2
}

; Intrinsic ops with hand-written builders.

; CHECK-LABEL: llvm.func @strictfp_custom_builders(
define <4 x float> @strictfp_custom_builders(ptr %ptr, i64 %stride, <4 x i1> %mask, <4 x ptr> %ptrs, <4 x float> %m) strictfp {
  ; CHECK: llvm.intr.experimental.noalias.scope.decl #{{.*}} strictfp
  call void @llvm.experimental.noalias.scope.decl(metadata !0) strictfp
  %scoped = load float, ptr %ptr, !alias.scope !0
  ; CHECK: llvm.intr.masked.load({{.*}}) <strictfp>
  %1 = call <4 x float> @llvm.masked.load.v4f32.p0(ptr %ptr, <4 x i1> %mask, <4 x float> poison) strictfp
  ; CHECK: llvm.intr.masked.store({{.*}}) <strictfp>
  call void @llvm.masked.store.v4f32.p0(<4 x float> %1, ptr %ptr, <4 x i1> %mask) strictfp
  ; CHECK: llvm.intr.masked.gather({{.*}}) <strictfp>
  %2 = call <4 x float> @llvm.masked.gather.v4f32.v4p0(<4 x ptr> %ptrs, <4 x i1> %mask, <4 x float> poison) strictfp
  ; CHECK: llvm.intr.masked.scatter({{.*}}) <strictfp>
  call void @llvm.masked.scatter.v4f32.v4p0(<4 x float> %2, <4 x ptr> %ptrs, <4 x i1> %mask) strictfp
  ; CHECK: llvm.intr.matrix.column.major.load {{.*}} strictfp :
  %3 = call <4 x float> @llvm.matrix.column.major.load.v4f32.i64(ptr %ptr, i64 %stride, i1 false, i32 2, i32 2) strictfp
  ; CHECK: llvm.intr.matrix.column.major.store {{.*}} strictfp :
  call void @llvm.matrix.column.major.store.v4f32.i64(<4 x float> %3, ptr %ptr, i64 %stride, i1 false, i32 2, i32 2) strictfp
  ; CHECK: llvm.intr.matrix.transpose {{.*}} strictfp :
  %4 = call <4 x float> @llvm.matrix.transpose.v4f32(<4 x float> %3, i32 2, i32 2) strictfp
  ; CHECK: llvm.intr.matrix.multiply {{.*}} strictfp :
  %5 = call <4 x float> @llvm.matrix.multiply.v4f32.v4f32.v4f32(<4 x float> %4, <4 x float> %m, i32 2, i32 2, i32 2) strictfp
  ret <4 x float> %5
}

!0 = !{!1}
!1 = distinct !{!1, !2}
!2 = distinct !{!2}
