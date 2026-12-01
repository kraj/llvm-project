// REQUIRES: amdgpu-registered-target, nvptx-registered-target

// RUN: %clang_cc1 -fopenmp -triple x86_64-unknown-unknown -fopenmp-targets=amdgcn-amd-amdhsa -emit-llvm %s -o - | FileCheck %s --check-prefix=HOST
// RUN: %clang_cc1 -fopenmp -triple x86_64-unknown-unknown -fopenmp-targets=amdgcn-amd-amdhsa -emit-llvm-bc %s -o %t-amdgcn-host.bc
// RUN: %clang_cc1 -fopenmp -triple amdgcn-amd-amdhsa -fopenmp-targets=amdgcn-amd-amdhsa -emit-llvm %s -fopenmp-is-target-device -fopenmp-host-ir-file-path %t-amdgcn-host.bc -o - | FileCheck %s --check-prefix=DEVICE
// RUN: %clang_cc1 -fopenmp -triple x86_64-unknown-unknown -fopenmp-targets=nvptx64-nvidia-cuda -emit-llvm-bc %s -o %t-nvptx-host.bc
// RUN: %clang_cc1 -fopenmp -triple nvptx64-nvidia-cuda -fopenmp-targets=nvptx64-nvidia-cuda -emit-llvm %s -fopenmp-is-target-device -fopenmp-host-ir-file-path %t-nvptx-host.bc -o - | FileCheck %s --check-prefix=DEVICE
// expected-no-diagnostics

// The device runtime executes a task immediately on the encountering thread,
// and an untied task re-enqueues itself at each task scheduling point, which
// the device runtime would run as a nested task and free twice. Check that an
// untied task in a target region is emitted as tied on the device: it is
// allocated with the tied flag (1), and its body neither switches on its part
// id nor calls __kmpc_omp_task. The host keeps the untied codegen.

void use(int);

void foo(void) {
#pragma omp target
  {
#pragma omp task untied
    {
      int local = 42;
      use(local);
#pragma omp taskyield
      use(local);
    }
  }
}

// The host version of the target region allocates the task untied (flags 0),
// and the task re-enqueues itself.
// HOST-LABEL: define internal void @__omp_offloading_{{.*}}_foo_l{{[0-9]+}}(
// HOST: call ptr @__kmpc_omp_task_alloc(ptr @{{.*}}, i32 %{{.*}}, i32 0,
// HOST-LABEL: define internal i32 @.omp_task_entry.(
// HOST: switch i32 %{{.*}}, label %.untied.done.
// HOST: call i32 @__kmpc_omp_task(
// HOST: call i32 @__kmpc_omp_taskyield(
// HOST: call i32 @__kmpc_omp_task(

// DEVICE-LABEL: define weak_odr protected {{.*}}void @__omp_offloading_{{.*}}_foo_l{{[0-9]+}}(
// DEVICE: call {{.*}}ptr @__kmpc_omp_task_alloc(ptr {{.*}}, i32 %{{.*}}, i32 1,
// DEVICE-LABEL: define internal {{.*}}i32 @"_omp_task_entry$"(
// DEVICE-NOT: .untied.
// DEVICE-NOT: call {{.*}}@__kmpc_omp_task(
// DEVICE: call {{.*}}@__kmpc_omp_taskyield(
// DEVICE-NOT: call {{.*}}@__kmpc_omp_task(
// DEVICE: ret i32 0
