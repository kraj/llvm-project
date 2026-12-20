//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation header for fabsf.
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIBC_SRC___SUPPORT_MATH_FABSF_H
#define LLVM_LIBC_SRC___SUPPORT_MATH_FABSF_H

#include "src/__support/CPP/type_traits.h"
#include "src/__support/FPUtil/basic_operations.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {
namespace math {

LIBC_INLINE constexpr float fabsf(float x) {
#if __has_builtin(__builtin_fabsf)
  if (!cpp::is_constant_evaluated())
    return __builtin_fabsf(x);
#endif // __builtin_fabsf
  return fputil::abs(x);
}

} // namespace math
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC___SUPPORT_MATH_FABSF_H
