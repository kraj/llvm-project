//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation header for copysignf16.
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIBC_SRC___SUPPORT_MATH_COPYSIGNF16_H
#define LLVM_LIBC_SRC___SUPPORT_MATH_COPYSIGNF16_H

#include "include/llvm-libc-macros/float16-macros.h"

#ifdef LIBC_TYPES_HAS_FLOAT16

#include "src/__support/CPP/type_traits.h"
#include "src/__support/FPUtil/manipulation_functions.h"
#include "src/__support/macros/config.h"
#include "src/__support/macros/properties/architectures.h"
#include "src/__support/macros/properties/cpu_features.h"

namespace LIBC_NAMESPACE_DECL {
namespace math {

LIBC_INLINE constexpr float16 copysignf16(float16 x, float16 y) {
  // Hexagon SelectionDAG cannot promote scalar f16 copysign, and AArch64
  // without native FP16 widens through fcvt (quieting sNaN / raising
  // FE_INVALID).
#if __has_builtin(__builtin_copysignf16) &&                                    \
    !defined(LIBC_TARGET_ARCH_IS_HEXAGON) &&                                   \
    (!defined(LIBC_TARGET_ARCH_IS_AARCH64) ||                                  \
     defined(LIBC_TARGET_CPU_HAS_FPU_HALF))
  if (!cpp::is_constant_evaluated())
    return __builtin_copysignf16(x, y);
#endif // __builtin_copysignf16
  return fputil::copysign(x, y);
}

} // namespace math
} // namespace LIBC_NAMESPACE_DECL

#endif // LIBC_TYPES_HAS_FLOAT16

#endif // LLVM_LIBC_SRC___SUPPORT_MATH_COPYSIGNF16_H
