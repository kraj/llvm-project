// RUN: mlir-translate -mlir-to-llvmir %s | FileCheck %s

// The `strictfp` attribute of an intrinsic op marks the call it translates to.

#domain = #llvm.alias_scope_domain<id = distinct[0]<>>
#scope = #llvm.alias_scope<id = distinct[1]<>, domain = #domain>

// CHECK-LABEL: define float @strictfp_intrinsics(
llvm.func @strictfp_intrinsics(%arg0: f32, %dst: !llvm.ptr, %src: !llvm.ptr, %len: i64) -> f32 attributes {strictfp} {
  // CHECK: call float @llvm.fabs.f32(float %{{.*}}) #[[$STRICT:[0-9]+]]
  %0 = llvm.intr.fabs(%arg0) strictfp : (f32) -> f32
  // CHECK: call void @llvm.memcpy.p0.p0.i64(ptr %{{.*}}, ptr %{{.*}}, i64 %{{.*}}, i1 false) #[[$STRICT]]
  "llvm.intr.memcpy"(%dst, %src, %len) <{isVolatile = false, strictfp}> : (!llvm.ptr, !llvm.ptr, i64) -> ()
  // CHECK: call void @llvm.trap() #[[$STRICT]]
  llvm.intr.trap strictfp
  // CHECK: call float @llvm.fabs.f32(float %{{.*}}){{$}}
  %1 = llvm.intr.fabs(%0) : (f32) -> f32
  llvm.return %1 : f32
}

// Intrinsic ops with hand-written builders.

// CHECK-LABEL: define <4 x float> @strictfp_custom_builders(
llvm.func @strictfp_custom_builders(%ptr: !llvm.ptr, %stride: i64, %mask: vector<4xi1>, %ptrs: vector<4x!llvm.ptr>, %m: vector<4xf32>) -> vector<4xf32> attributes {strictfp} {
  // CHECK: call void @llvm.experimental.noalias.scope.decl(metadata !{{[0-9]+}}) #[[$STRICT]]
  llvm.intr.experimental.noalias.scope.decl #scope strictfp
  // CHECK: call <4 x float> @llvm.masked.load.v4f32.p0(ptr %{{.*}}, <4 x i1> %{{.*}}, <4 x float> poison) #[[$STRICT]]
  %poison = llvm.mlir.poison : vector<4xf32>
  %0 = llvm.intr.masked.load(%ptr, %mask, %poison) <strictfp> : (!llvm.ptr, vector<4xi1>, vector<4xf32>) -> vector<4xf32>
  // CHECK: call void @llvm.masked.store.v4f32.p0({{.*}}) #[[$STRICT]]
  llvm.intr.masked.store(%0, %ptr, %mask) <strictfp> : vector<4xf32>, vector<4xi1> into !llvm.ptr
  // CHECK: call <4 x float> @llvm.masked.gather.v4f32.v4p0({{.*}}) #[[$STRICT]]
  %1 = llvm.intr.masked.gather(%ptrs, %mask) <strictfp> : (vector<4x!llvm.ptr>, vector<4xi1>) -> vector<4xf32>
  // CHECK: call void @llvm.masked.scatter.v4f32.v4p0({{.*}}) #[[$STRICT]]
  llvm.intr.masked.scatter(%1, %ptrs, %mask) <strictfp> : vector<4xf32>, vector<4xi1> into vector<4x!llvm.ptr>
  // CHECK: call <4 x float> @llvm.matrix.column.major.load.v4f32.i64({{.*}}) #[[$STRICT]]
  %2 = llvm.intr.matrix.column.major.load %ptr, <stride=%stride>, is_volatile = false, rows = 2, columns = 2 strictfp : vector<4xf32> from !llvm.ptr stride i64
  // CHECK: call void @llvm.matrix.column.major.store.v4f32.i64({{.*}}) #[[$STRICT]]
  llvm.intr.matrix.column.major.store %2, %ptr, <stride=%stride>, is_volatile = false, rows = 2, columns = 2 strictfp : vector<4xf32> to !llvm.ptr stride i64
  // CHECK: call <4 x float> @llvm.matrix.transpose.v4f32({{.*}}) #[[$STRICT]]
  %3 = llvm.intr.matrix.transpose %2, rows = 2, columns = 2 strictfp : vector<4xf32> into vector<4xf32>
  // CHECK: call <4 x float> @llvm.matrix.multiply.v4f32.v4f32.v4f32(<4 x float> %{{.*}}, <4 x float> %{{.*}}, i32 2, i32 2, i32 2) #[[$STRICT]]
  %4 = llvm.intr.matrix.multiply %3, %m, lhs_rows = 2, lhs_columns = 2, rhs_columns = 2 strictfp : (vector<4xf32>, vector<4xf32>) -> vector<4xf32>
  llvm.return %4 : vector<4xf32>
}

// CHECK: attributes #[[$STRICT]] = { strictfp }
