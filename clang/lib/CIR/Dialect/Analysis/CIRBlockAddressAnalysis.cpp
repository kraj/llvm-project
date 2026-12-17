//===- CIRBlockAddressAnalysis.cpp - Address-taken labels -----------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "clang/CIR/Dialect/Analysis/CIRBlockAddressAnalysis.h"

using namespace cir;

BlockAddressAnalysis::BlockAddressAnalysis(mlir::ModuleOp module) {
  // Labels named by cir.block_address ops go after those named by attributes.
  llvm::SmallVector<std::pair<mlir::StringAttr, LabelAttr>> opLabels;
  module.walk([&](mlir::Operation *op) {
    walkBlockAddressLabels(op, [&](mlir::StringAttr func, LabelAttr label) {
      if (mlir::isa<BlockAddressOp>(op))
        opLabels.emplace_back(func, label);
      else
        labels[func].insert(label);
    });
  });
  for (auto [func, label] : opLabels)
    labels[func].insert(label);
}

llvm::ArrayRef<LabelAttr>
BlockAddressAnalysis::getLabels(mlir::StringAttr func) const {
  auto it = labels.find(func);
  return it == labels.end() ? llvm::ArrayRef<LabelAttr>()
                            : it->second.getArrayRef();
}
