set(LLVM_LINK_COMPONENTS
  AsmParser
  Core
  Support
  UBAwareInterpreter
  )

add_llvm_unittest(UBAwareInterpreterTests
  MultithreadingTest.cpp
  )
