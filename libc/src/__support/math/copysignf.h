//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation header for copysignf.
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIBC_SRC___SUPPORT_MATH_COPYSIGNF_H
#define LLVM_LIBC_SRC___SUPPORT_MATH_COPYSIGNF_H

#include "src/__support/CPP/type_traits.h"
#include "src/__support/FPUtil/manipulation_functions.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {
namespace math {

LIBC_INLINE constexpr float copysignf(float x, float y) {
#if __has_builtin(__builtin_copysignf)
  if (!cpp::is_constant_evaluated())
    return __builtin_copysignf(x, y);
#endif // __builtin_copysignf
  return fputil::copysign(x, y);
}

} // namespace math
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC___SUPPORT_MATH_COPYSIGNF_H
