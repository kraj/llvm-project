# Keep CUF attributes as a separate library as FIR and HLFIR depend on it. 
add_flang_library(CUFAttrs
  CUFAttr.cpp

  DEPENDS
  CUFAttrsIncGen

  LINK_COMPONENTS
  AsmParser
  AsmPrinter
  Remarks

  MLIR_LIBS
  MLIRTargetLLVMIRExport
)

# Preserve the LLVM components' default visibility in shared-library exports.
# Attribute parser/printer definitions need the dialect declaration.
target_link_libraries(CUFAttrs PRIVATE
  "$<BUILD_LOCAL_INTERFACE:$<COMPILE_ONLY:CUFDialect>>")
llvm_add_generated_header_bridge(CUFAttrs)
