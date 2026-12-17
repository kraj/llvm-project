//===- CIRBlockAddressAnalysis.h - Address-taken labels ---------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file declares an analysis that collects, per function, the labels whose
// address the module takes.
//
//===----------------------------------------------------------------------===//

#ifndef CLANG_CIR_DIALECT_ANALYSIS_CIRBLOCKADDRESSANALYSIS_H
#define CLANG_CIR_DIALECT_ANALYSIS_CIRBLOCKADDRESSANALYSIS_H

#include "mlir/IR/BuiltinOps.h"
#include "clang/CIR/Dialect/IR/CIRDialect.h"
#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/SetVector.h"

namespace cir {

/// The labels whose address the module takes, by function.
///
/// An address is taken by a `cir.block_address`, or by a `#cir.block_addr_info`
/// or `#cir.block_addr_diff` (both labels) held by a `cir.global`, by an op
/// nested in a global, or by a `cir.const` (see walkBlockAddressLabels).
///
/// The labels of a function come in a fixed order: first those named by
/// attributes, then those named by `cir.block_address` ops, each in the
/// post-order of a module walk. A label is listed once, at its first
/// occurrence, so an indirect branch built from this list has a deterministic
/// successor order.
///
/// The result reflects the module when the analysis was constructed. A pass
/// that adds, removes or changes a block address, or renames a function, must
/// not mark it preserved.
class BlockAddressAnalysis {
public:
  explicit BlockAddressAnalysis(mlir::ModuleOp module);

  /// The address-taken labels of the function named `func`.
  llvm::ArrayRef<LabelAttr> getLabels(mlir::StringAttr func) const;

private:
  llvm::DenseMap<mlir::StringAttr, llvm::SmallSetVector<LabelAttr, 4>> labels;
};

} // namespace cir

#endif // CLANG_CIR_DIALECT_ANALYSIS_CIRBLOCKADDRESSANALYSIS_H
