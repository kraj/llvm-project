//===-- cir-offload-merge/cir-offload-merge.cpp ---------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// \file
// This tool combines a host CIR module and its device CIR modules into a
// single module marked as an offload container (carrying the
// `cir.offload.container` unit attribute), and splits such a module back into
// its nested modules.
//
//===----------------------------------------------------------------------===//

#include "mlir/Bytecode/BytecodeWriter.h"
#include "mlir/IR/AttrTypeSubElements.h"
#include "mlir/IR/BuiltinAttributes.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/IR/OwningOpRef.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Parser/Parser.h"
#include "mlir/Support/FileUtilities.h"
#include "clang/CIR/Dialect/IR/CIRDialect.h"
#include "clang/CIR/InitAllDialects.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/Option/OptionsStruct.h"
#include "llvm/Support/InitLLVM.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/ToolOutputFile.h"
#include "llvm/Support/WithColor.h"

#include <optional>
#include <string>

#define OPTIONS_STRUCT_DECL
#define OPTIONS_STRUCT_DEFS
#include "Opts.inc"

// The host/device role and language of a module come from the LangOptions
// that CIRGen records in cir.lowering_options.
static mlir::FailureOr<cir::LoweringOptionsAttr>
getLoweringOptions(mlir::ModuleOp moduleOp) {
  auto loweringOpts = moduleOp->getAttrOfType<cir::LoweringOptionsAttr>(
      cir::CIRDialect::getLoweringOptionsAttrName());
  if (!loweringOpts) {
    mlir::emitError(moduleOp.getLoc())
        << "expected '" << cir::CIRDialect::getLoweringOptionsAttrName()
        << "' attribute";
    return mlir::failure();
  }
  if (loweringOpts.getSyclIsDevice()) {
    mlir::emitError(moduleOp.getLoc(),
                    "SYCL compilations are not supported yet");
    return mlir::failure();
  }
  if (!loweringOpts.getCuda()) {
    mlir::emitError(moduleOp.getLoc(), "expected a CUDA or HIP compilation");
    return mlir::failure();
  }
  return loweringOpts;
}

static void setOffloadAttrs(mlir::ModuleOp moduleOp, llvm::StringRef name,
                            cir::OffloadKind offloadKind) {
  // LoweringPrepare names global initializers after the module, so keep the
  // name CIRGen gave it for split to restore.
  if (std::optional<llvm::StringRef> sourceName = moduleOp.getSymName())
    moduleOp->setAttr(
        cir::CIRDialect::getOffloadSourceNameAttrName(),
        mlir::StringAttr::get(moduleOp.getContext(), *sourceName));
  moduleOp.setSymName(name);
  moduleOp->setAttr(
      cir::CIRDialect::getOffloadKindAttrName(),
      cir::OffloadKindAttr::get(moduleOp.getContext(), offloadKind));
}

using RenameFn = llvm::function_ref<mlir::StringAttr(mlir::StringAttr)>;

// Makes the replacer map every named record to the one called getNewName(name).
// The new records are only given a body if completeRecords is set.
static void addRecordRenaming(mlir::CyclicAttrTypeReplacer &replacer,
                              RenameFn getNewName, bool completeRecords) {
  auto getRenamed = [getNewName](mlir::Type type) -> cir::RecordType {
    auto record = mlir::dyn_cast<cir::RecordType>(type);
    if (!record || !record.getName())
      return {};
    mlir::StringAttr newName = getNewName(record.getName());
    if (record.isUnion())
      return cir::UnionType::get(type.getContext(), newName);
    return cir::StructType::get(type.getContext(), newName, record.isClass());
  };

  // A recursive record refers to its renamed self before that has a body.
  replacer.addCycleBreaker(
      [getRenamed](mlir::Type type) -> std::optional<mlir::Type> {
        if (cir::RecordType renamed = getRenamed(type))
          return renamed;
        return std::nullopt;
      });

  using Result = std::optional<std::pair<mlir::Type, mlir::WalkResult>>;
  replacer.addReplacement(
      [&replacer, getRenamed, completeRecords](mlir::Type type) -> Result {
        auto replaceAll = [&](llvm::ArrayRef<mlir::Type> types) {
          return llvm::map_to_vector(
              types, [&](mlir::Type type) { return replacer.replace(type); });
        };

        // The generic replacement cannot rebuild a function type that returns
        // void.
        if (auto func = mlir::dyn_cast<cir::FuncType>(type))
          return {{func.clone(replaceAll(func.getInputs()),
                              replacer.replace(func.getReturnType())),
                   mlir::WalkResult::skip()}};

        cir::RecordType renamed = getRenamed(type);
        if (!renamed)
          return std::nullopt;
        auto record = mlir::cast<cir::RecordType>(type);
        if (completeRecords && record.isComplete() && renamed.isIncomplete()) {
          // Union padding is made of chars, so there is nothing to rename in
          // it.
          auto unionType = mlir::dyn_cast<cir::UnionType>(type);
          renamed.complete(replaceAll(record.getMembers()), record.getPacked(),
                           unionType ? unionType.getPadding() : mlir::Type(),
                           record.getMemberKinds());
        }
        return {{renamed, mlir::WalkResult::skip()}};
      });
}

static void renameRecords(mlir::ModuleOp moduleOp, RenameFn getNewName) {
  mlir::CyclicAttrTypeReplacer replacer;
  addRecordRenaming(replacer, getNewName, /*completeRecords=*/true);
  replacer.recursivelyReplaceElementsIn(moduleOp, /*replaceAttrs=*/true,
                                        /*replaceLocs=*/false,
                                        /*replaceTypes=*/true);

  // The record layouts are looked up by record name.
  llvm::StringRef layoutsName = cir::CIRDialect::getRecordLayoutsAttrName();
  if (auto layouts =
          moduleOp->getAttrOfType<mlir::DictionaryAttr>(layoutsName)) {
    auto renamed =
        llvm::map_to_vector(layouts, [&](mlir::NamedAttribute layout) {
          return mlir::NamedAttribute(getNewName(layout.getName()),
                                      layout.getValue());
        });
    moduleOp->setAttr(
        layoutsName, mlir::DictionaryAttr::get(moduleOp.getContext(), renamed));
  }
}

static llvm::SetVector<cir::RecordType>
collectNamedRecords(mlir::ModuleOp moduleOp) {
  llvm::SetVector<cir::RecordType> records;
  mlir::AttrTypeWalker walker;
  walker.addWalk([&](mlir::Type type) {
    if (auto record = mlir::dyn_cast<cir::RecordType>(type);
        record && record.getName())
      records.insert(record);
  });
  moduleOp->walk([&](mlir::Operation *op) {
    walker.walk(op->getAttrDictionary());
    for (mlir::Type type : op->getResultTypes())
      walker.walk(type);
    for (mlir::Region &region : op->getRegions())
      for (mlir::Block &block : region)
        for (mlir::Type type : block.getArgumentTypes())
          walker.walk(type);
  });
  return records;
}

// Copies a module into another context, with tempSuffix added to every record
// name. The names then cannot clash with those already in that context, and
// every record can still be given its final name there.
static mlir::OwningOpRef<mlir::ModuleOp>
copyToContext(mlir::MLIRContext &context, mlir::ModuleOp source,
              llvm::StringRef tempSuffix) {
  renameRecords(source, [&](mlir::StringAttr name) {
    return mlir::StringAttr::get(name.getContext(),
                                 name.getValue() + tempSuffix);
  });

  // Operations cannot change context, so go through bytecode.
  std::string bytecode;
  llvm::raw_string_ostream os(bytecode);
  if (mlir::failed(mlir::writeBytecodeToFile(source, os)))
    return {};
  return mlir::parseSourceString<mlir::ModuleOp>(
      bytecode, mlir::ParserConfig(&context, /*verifyAfterParse=*/false));
}

// Moves a module into another context. A context holds one body per record
// name, but host and device may give a name different bodies: unnamed records
// are numbered per compilation, and members can depend on __CUDA_ARCH__. Such
// a record is renamed to <name>.<module name>. The others keep their name, so
// that host and device still agree on the types they share.
static mlir::OwningOpRef<mlir::ModuleOp>
importModule(mlir::MLIRContext &context, mlir::ModuleOp source) {
  std::string suffix = ("." + *source.getSymName()).str();

  // Records can be compared once they are in the new context, where equal types
  // are the same object.
  std::string importSuffix = ".import" + suffix;
  mlir::OwningOpRef<mlir::ModuleOp> moduleOp =
      copyToContext(context, source, importSuffix);
  if (!moduleOp)
    return {};

  // How many names were already taken by a different body, per record name.
  llvm::StringMap<unsigned> numClashes;
  auto getFinalName = [&](mlir::StringAttr importName) {
    llvm::StringRef name = importName.getValue();
    name.consume_back(importSuffix);
    unsigned clashes = numClashes.lookup(name);
    if (clashes == 0)
      return mlir::StringAttr::get(&context, name);
    std::string newName = (name + suffix).str();
    if (clashes > 1)
      newName += "." + std::to_string(clashes - 1);
    return mlir::StringAttr::get(&context, newName);
  };

  // Renaming a record changes the body of the records that contain it, so
  // repeat until no clash is left.
  llvm::SetVector<cir::RecordType> records = collectNamedRecords(*moduleOp);
  bool changed = true;
  while (changed) {
    changed = false;
    mlir::CyclicAttrTypeReplacer replacer;
    addRecordRenaming(replacer, getFinalName, /*completeRecords=*/false);
    // Look the names up first: numClashes changes in the loop below.
    auto finalRecords =
        llvm::map_to_vector(records, [&](cir::RecordType record) {
          return mlir::cast<cir::RecordType>(replacer.replace(record));
        });
    for (auto [record, existing] : llvm::zip_equal(records, finalRecords)) {
      if (record.isIncomplete() || existing.isIncomplete())
        continue;
      auto padding = [](cir::RecordType type) {
        auto unionType = mlir::dyn_cast<cir::UnionType>(type);
        return unionType ? unionType.getPadding() : mlir::Type();
      };
      bool sameBody =
          record.getPacked() == existing.getPacked() &&
          record.getMemberKinds() == existing.getMemberKinds() &&
          padding(record) == padding(existing) &&
          llvm::equal(record.getMembers(), existing.getMembers(),
                      [&](mlir::Type member, mlir::Type existingMember) {
                        return replacer.replace(member) == existingMember;
                      });
      if (sameBody)
        continue;
      llvm::StringRef name = record.getName().getValue();
      name.consume_back(importSuffix);
      ++numClashes[name];
      changed = true;
    }
  }

  renameRecords(*moduleOp, getFinalName);
  return moduleOp;
}

static mlir::OwningOpRef<mlir::ModuleOp>
combineInputs(mlir::MLIRContext &context,
              llvm::ArrayRef<llvm::StringRef> InputFileNames) {
  mlir::Location unknownLoc = mlir::UnknownLoc::get(&context);
  mlir::OwningOpRef<mlir::ModuleOp> hostModule;
  llvm::SmallVector<mlir::OwningOpRef<mlir::ModuleOp>> deviceModules;
  std::optional<bool> isHIP;

  for (llvm::StringRef fileName : InputFileNames) {
    // The first input has nothing to clash with. The others are parsed on
    // their own and then imported.
    bool isFirst = !hostModule && deviceModules.empty();
    mlir::MLIRContext ownContext(context.getDialectRegistry());
    mlir::OwningOpRef<mlir::ModuleOp> moduleOp =
        mlir::parseSourceFile<mlir::ModuleOp>(
            fileName, mlir::ParserConfig(isFirst ? &context : &ownContext));
    if (!moduleOp) {
      mlir::emitError(unknownLoc)
          << "failed to parse input file '" << fileName << "'";
      return {};
    }

    mlir::FailureOr<cir::LoweringOptionsAttr> loweringOpts =
        getLoweringOptions(*moduleOp);
    if (mlir::failed(loweringOpts))
      return {};

    // A CUDA host cannot be combined with HIP devices, or the other way round.
    if (!isHIP)
      isHIP = loweringOpts->getHip();
    if (loweringOpts->getHip() != *isHIP) {
      mlir::emitError(moduleOp->getLoc(),
                      "expected all inputs to be CUDA or all to be HIP");
      return {};
    }

    bool isDevice = loweringOpts->getCudaIsDevice();
    if (!isDevice && hostModule) {
      mlir::emitError(moduleOp->getLoc(), "expected exactly one host module");
      return {};
    }
    if (isDevice)
      setOffloadAttrs(*moduleOp,
                      ("device_" + llvm::Twine(deviceModules.size())).str(),
                      cir::OffloadKind::Device);
    else
      setOffloadAttrs(*moduleOp, "host", cir::OffloadKind::Host);

    if (!isFirst) {
      moduleOp = importModule(context, *moduleOp);
      if (!moduleOp) {
        mlir::emitError(unknownLoc)
            << "failed to import input file '" << fileName << "'";
        return {};
      }
    }

    if (isDevice)
      deviceModules.push_back(std::move(moduleOp));
    else
      hostModule = std::move(moduleOp);
  }

  if (!hostModule) {
    mlir::emitError(unknownLoc, "expected exactly one host module");
    return {};
  }
  if (deviceModules.empty()) {
    mlir::emitError(unknownLoc, "expected at least one device module");
    return {};
  }

  // The container verifier expects the host module first, followed by the
  // device modules.
  mlir::ModuleOp container = mlir::ModuleOp::create(unknownLoc);
  container->setAttr(cir::CIRDialect::getOffloadContainerAttrName(),
                     mlir::UnitAttr::get(&context));
  container.getBody()->push_back(hostModule.release());
  for (mlir::OwningOpRef<mlir::ModuleOp> &deviceModule : deviceModules)
    container.getBody()->push_back(deviceModule.release());
  return container;
}

static int writeModuleToOutput(mlir::ModuleOp moduleOp,
                               llvm::StringRef outputFileName) {
  // Type aliases are only printed for an operation without a parent.
  assert(!moduleOp->getParentOp() && "expected a top-level module");
  std::string errorMessage;
  std::unique_ptr<llvm::ToolOutputFile> outputFile =
      mlir::openOutputFile(outputFileName, &errorMessage, /*isText=*/true);
  if (!outputFile) {
    mlir::emitError(moduleOp.getLoc(), errorMessage);
    return 1;
  }

  // TODO: Support bytecode output.
  moduleOp->print(outputFile->os());
  outputFile->os() << '\n';
  outputFile->keep();
  return 0;
}

// Undoes setOffloadAttrs.
static void restoreModule(mlir::ModuleOp moduleOp) {
  moduleOp->removeAttr(cir::CIRDialect::getOffloadKindAttrName());
  auto sourceName = moduleOp->getAttrOfType<mlir::StringAttr>(
      cir::CIRDialect::getOffloadSourceNameAttrName());
  if (!sourceName) {
    moduleOp.removeSymNameAttr();
    return;
  }
  moduleOp.setSymNameAttr(sourceName);
  moduleOp->removeAttr(cir::CIRDialect::getOffloadSourceNameAttrName());
}

// Follows the driver's naming of offload files: <stem>-<kind>-<triple>. The
// stem comes from the source file the module was compiled from.
static std::string getOutputBaseName(mlir::ModuleOp moduleOp, bool isHost,
                                     llvm::StringRef inputFileName,
                                     llvm::StringRef outputPrefix) {
  llvm::SmallString<128> baseName(outputPrefix);
  if (baseName.empty()) {
    auto sourceName = moduleOp->getAttrOfType<mlir::StringAttr>(
        cir::CIRDialect::getOffloadSourceNameAttrName());
    baseName = llvm::sys::path::parent_path(inputFileName);
    llvm::sys::path::append(
        baseName, llvm::sys::path::stem(sourceName ? sourceName.getValue()
                                                   : inputFileName));
  }

  auto loweringOpts = moduleOp->getAttrOfType<cir::LoweringOptionsAttr>(
      cir::CIRDialect::getLoweringOptionsAttrName());
  if (isHost)
    baseName += "-host";
  else if (!loweringOpts)
    baseName += "-device";
  else
    baseName += loweringOpts.getHip() ? "-hip" : "-cuda";

  if (auto triple = moduleOp->getAttrOfType<mlir::StringAttr>(
          cir::CIRDialect::getTripleAttrName())) {
    baseName += "-";
    baseName += triple.getValue();
  }
  return baseName.str().str();
}

// Writes each nested module of the container to its own file. Modules that
// would get the same name, e.g. devices that only differ in their arch, get
// their index among those modules appended.
static int splitInput(llvm::StringRef inputFileName,
                      llvm::StringRef outputPrefix,
                      mlir::MLIRContext &context) {
  mlir::OwningOpRef<mlir::ModuleOp> container =
      mlir::parseSourceFile<mlir::ModuleOp>(inputFileName,
                                            mlir::ParserConfig(&context));
  if (!container) {
    mlir::emitError(mlir::UnknownLoc::get(&context))
        << "failed to parse input file '" << inputFileName << "'";
    return 1;
  }
  if (!(*container)->hasAttr(cir::CIRDialect::getOffloadContainerAttrName())) {
    mlir::emitError(container->getLoc(),
                    "expected input to be an offload container");
    return 1;
  }

  // The container verifier guarantees the host module comes first.
  llvm::SmallVector<std::pair<mlir::ModuleOp, std::string>> outputs;
  llvm::StringMap<unsigned> numUses;
  for (mlir::ModuleOp nestedModule : container->getOps<mlir::ModuleOp>()) {
    std::string baseName = getOutputBaseName(nestedModule, outputs.empty(),
                                             inputFileName, outputPrefix);
    ++numUses[baseName];
    outputs.emplace_back(nestedModule, std::move(baseName));
  }

  llvm::StringMap<unsigned> nextIndex;
  for (auto &[nestedModule, baseName] : outputs) {
    std::string outputFileName = baseName;
    if (numUses[baseName] > 1)
      outputFileName += "-" + std::to_string(nextIndex[baseName]++);
    outputFileName += ".cir";

    nestedModule->remove();
    mlir::OwningOpRef<mlir::ModuleOp> detachedModule(nestedModule);
    restoreModule(*detachedModule);
    if (int errorCode = writeModuleToOutput(*detachedModule, outputFileName))
      return errorCode;
  }
  return 0;
}

int main(int argc, char **argv) {
  llvm::InitLLVM y(argc, argv);
  llvm::BumpPtrAllocator Alloc;
  CIROffloadMergeOptions Opts;
  llvm::SmallVector<llvm::StringRef> InputFileNames;
  if (llvm::Error E =
          llvm::opt::parseToolArgs(Opts, argc, argv, Alloc, InputFileNames)) {
    llvm::WithColor::error(llvm::errs(), "cir-offload-merge")
        << llvm::toString(std::move(E)) << '\n';
    return 1;
  }
  if (Opts.help) {
    CIROffloadMergeOptions::optTable().printHelp(
        llvm::outs(), "cir-offload-merge [options] <input files>",
        "CIR host-device offload merge");
    return 0;
  }

  mlir::DialectRegistry registry;
  cir::registerAllDialects(registry);
  mlir::MLIRContext context(registry);
  context.loadDialect<cir::CIRDialect>();
  mlir::Location unknownLoc = mlir::UnknownLoc::get(&context);

  if (Opts.combine == Opts.split) {
    mlir::emitError(unknownLoc, "expected exactly one of -combine or -split");
    return 1;
  }
  if (InputFileNames.empty()) {
    mlir::emitError(unknownLoc, "no input files");
    return 1;
  }

  if (Opts.split) {
    if (InputFileNames.size() != 1) {
      mlir::emitError(unknownLoc, "split mode expects exactly one input");
      return 1;
    }
    return splitInput(InputFileNames.front(), Opts.o, context);
  }

  mlir::OwningOpRef<mlir::ModuleOp> container =
      combineInputs(context, InputFileNames);
  if (!container)
    return 1;
  if (mlir::failed(mlir::verify(*container))) {
    mlir::emitError(container->getLoc(), "failed to verify combined module");
    return 1;
  }

  return writeModuleToOutput(*container, Opts.o.empty() ? "-" : Opts.o);
}
