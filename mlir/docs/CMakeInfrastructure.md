# CMake Infrastructure

[TOC]

MLIR extends LLVM's CMake infrastructure with helpers for TableGen, libraries,
dialects, interfaces, tools, installation, and aggregate libraries. This guide
describes the MLIR-specific conventions implemented by
[`AddMLIR.cmake`][addmlir]. The LLVM CMake documentation still applies to the
underlying LLVM helpers.

## Loading the MLIR CMake modules

The monorepo build loads the required modules. An out-of-tree project using an
installed MLIR package normally starts with:

~~~cmake
find_package(MLIR REQUIRED CONFIG)

list(APPEND CMAKE_MODULE_PATH "${MLIR_CMAKE_DIR}")
list(APPEND CMAKE_MODULE_PATH "${LLVM_CMAKE_DIR}")
include(TableGen)
include(AddLLVM)
include(AddMLIR)
include(HandleLLVMOptions)
~~~

The project under `mlir/examples/standalone` is the canonical out-of-tree
template.

## Source layout

Public declarations normally live below `mlir/include/mlir`, with
implementations in the corresponding directory below `mlir/lib`. For example,
a dialect declared in `include/mlir/Dialect/Foo/IR` is normally implemented by
a library in `lib/Dialect/Foo/IR`. Generated `.inc` files are written to the
matching directory of the build tree.

## TableGen

For custom outputs, set `LLVM_TARGET_DEFINITIONS`, call `mlir_tablegen` once
for each output, and finish with the helper matching the output.
`add_mlir_dialect` performs all three steps for standard dialect fragments:

| Helper | Intended output |
| --- | --- |
| `add_mlir_dialect` | Standard operation, type, and dialect fragments |
| `add_mlir_dialect_tablegen_target` | Other dialect-specific headers |
| `add_mlir_generic_tablegen_target` | Dialect-independent headers |
| `add_public_tablegen_target` | A library-specific header or source |

`add_mlir_dialect_tablegen_target` and `add_mlir_generic_tablegen_target`
are `add_public_tablegen_target` plus registration in `mlir-headers` and
`mlir-generic-headers` respectively.

For example:

~~~cmake
set(LLVM_TARGET_DEFINITIONS FooPatterns.td)
mlir_tablegen(FooPatterns.h.inc -gen-rewriters)
add_public_tablegen_target(MLIRFooPatternsIncGen)
~~~

`mlir-generic-headers` collects dialect-independent public generation targets,
and every MLIR library depends on it. `mlir-headers` also includes
dialect-specific targets and remains available for explicit compatibility
dependencies. Libraries no longer depend on `mlir-headers` implicitly.

### Dialects

The common dialect declaration is:

~~~cmake
add_mlir_dialect(FooOps foo)
~~~

This generates operation, type, and dialect declaration and definition
fragments and creates `MLIRFooOpsIncGen`:

~~~cmake
add_mlir_dialect_library(MLIRFooDialect
  FooDialect.cpp
  FooOps.cpp

  DEPENDS
  MLIRFooOpsIncGen

  LINK_LIBS PUBLIC
  MLIRIR
  )
~~~

### Operation, type, and attribute interfaces

`add_mlir_interface(FooOpInterface)` emits operation-interface declaration and
definition fragments. `add_mlir_type_interface(FooTypeInterface)` does the same
for a type interface. Attribute interfaces and specialized interface forms use
the corresponding `mlir_tablegen` generators followed by a dialect or generic
TableGen target.

### Passes

Pass declarations use `-gen-pass-decls`; C API fragments may be emitted from
the same `.td` file:

~~~cmake
set(LLVM_TARGET_DEFINITIONS Passes.td)
mlir_tablegen(Passes.h.inc -gen-pass-decls -name Foo)
mlir_tablegen(Passes.capi.h.inc -gen-pass-capi-header --prefix Foo)
mlir_tablegen(Passes.capi.cpp.inc -gen-pass-capi-impl --prefix Foo)
add_mlir_dialect_tablegen_target(MLIRFooPassIncGen)
~~~

### PDLL and generated documentation

Use `add_mlir_pdll_library` to compile a PDLL source and make its generated
output available to another target. Use `add_mlir_doc` for generated dialect,
operation, type, attribute, interface, or pass documentation. Documentation
targets are collected under the `mlir-doc` aggregate and are not compilation
prerequisites unless a source target explicitly consumes their output.

## Libraries

`add_mlir_library` is the base helper for MLIR libraries:

~~~cmake
add_mlir_library(MLIRFooTransforms
  FooTransforms.cpp

  ADDITIONAL_HEADER_DIRS
  ${MLIR_MAIN_INCLUDE_DIR}/mlir/Dialect/Foo

  DEPENDS
  MLIRFooTransformsIncGen

  LINK_COMPONENTS
  Support

  LINK_LIBS PUBLIC
  MLIRFooDialect
  MLIRPass
  )
~~~

`LINK_COMPONENTS` names LLVM components. `LINK_LIBS` names CMake or MLIR
library targets. Keeping them separate allows LLVM and MLIR to substitute their
monolithic shared libraries correctly.

Frequently used options include:

| Option | Purpose |
| --- | --- |
| `SHARED` or `OBJECT` | Select a non-default library form |
| `INSTALL_WITH_TOOLCHAIN` | Install with the toolchain distribution |
| `EXCLUDE_FROM_LIBMLIR` | Exclude the library from monolithic MLIR |
| `DISABLE_INSTALL` | Omit standard installation rules |
| `ENABLE_AGGREGATION` | Make objects available to an MLIR aggregate |
| `STANDALONE` | Do not add the implicit `LLVMSupport` dependency |
| `ADDITIONAL_HEADERS` | Associate individual headers with the target |
| `ADDITIONAL_HEADER_DIRS` | Add public headers to IDE source groups |
| `DEPENDS` | Add the library's non-library build prerequisites |

Prefer the wrapper describing a library's role:

| Helper | Additional behavior |
| --- | --- |
| `add_mlir_dialect_library` | Records a target in `MLIR_DIALECT_LIBS` |
| `add_mlir_conversion_library` | Records it in `MLIR_CONVERSION_LIBS` |
| `add_mlir_extension_library` | Records it in `MLIR_EXTENSION_LIBS` |
| `add_mlir_translation_library` | Records it in `MLIR_TRANSLATION_LIBS` |
| `add_mlir_public_c_api_library` | Creates an aggregatable C API library |

The global categories support tools and aggregates that intentionally collect
an entire class of libraries. Ordinary libraries should list only their actual
dependencies.

### Link visibility

Choose `LINK_LIBS` visibility from the C++ interface:

| Declaration | Meaning |
| --- | --- |
| `PUBLIC A` | The target and its consumers use `A` |
| `PRIVATE A` | Only the target implementation uses `A` |
| `INTERFACE A` | Only consumers use `A` |

Unqualified `LINK_LIBS` entries are `PUBLIC` for static libraries and
`PRIVATE` for shared libraries. Use explicit visibility when the distinction
matters.

Use `mlir_target_link_libraries` to link MLIR libraries that are part of
`libMLIR` into a target that is not (a tool, a test library, an
`EXCLUDE_FROM_LIBMLIR` library); it links `libMLIR` instead when
`MLIR_LINK_MLIR_DYLIB` is on. Raw `target_link_libraries` calls also participate
in generated-header ordering.

### Generated-header dependencies

Four rules describe generated-header dependencies:

1. Prefer library dependencies over foreign generator targets.
2. List your own generators in `DEPENDS`.
3. For another library's header included without linking its implementation,
   use `"$<COMPILE_ONLY:Lib>"` in `LINK_LIBS`.
4. If one generated header needs another generator's output, use
   `add_dependencies(A B)` between the generation targets.

Use `PUBLIC` when a public header needs the dependency and `PRIVATE` when only
implementation sources need it. Keep `PRIVATE` items before `PUBLIC` ones:
LLVM component links inherit the last keyword in `LINK_LIBS`.

~~~cmake
add_mlir_dialect_library(MLIRTosaDialect
  TosaOps.cpp
  # ...
  LINK_LIBS
  PRIVATE
  "$<COMPILE_ONLY:MLIRShardingInterface>"
  PUBLIC
  MLIRIR
  # ...
  )
~~~

Use an ordinary link when the consumer uses the owner's symbols. This also
applies to public inline or template code that calls the owner's out-of-line
functions; that dependency must be `PUBLIC`.

Including an interface header or declaring that an operation implements an
interface does not by itself require linking the interface library. Use
`PUBLIC "$<COMPILE_ONLY:Lib>"` when a public header needs its declarations
without using its compiled implementation. Downstream code that directly calls
the interface's out-of-line methods must link its library itself.

Compile-only dependencies also allow header access across layering boundaries,
such as a dialect enum header needed by a lower-level library, without creating
a link cycle.

TableGen targets carry the `LLVM_GENERATED_HEADER_TARGET` marker. A custom
non-TableGen generator opts in by setting that target property to `TRUE`,
before or after the library that names it is created. Only explicit `DEPENDS`
entries are published; `LLVM_COMMON_DEPENDS` does not contribute to consumers.
If a generator has no owning library, each consumer keeps it in `DEPENDS`.

A TableGen target whose output is included only by its owner's sources can
opt out. Set `LLVM_GENERATED_HEADER_TARGET` to `FALSE` on it before the
library that lists it in `DEPENDS` is declared.

| Link item on a library | Generators reaching its compilation |
| --- | --- |
| `PUBLIC` or `PRIVATE` library | The library's own and its public closure |
| `PUBLIC` or `PRIVATE` `$<COMPILE_ONLY:Lib>` | Same, without linking `Lib` |
| Library built shared | As above, plus unkeyed libraries and components |
| `INTERFACE` item | None; it reaches dependents instead |
| `$<LINK_ONLY:...>`, including a static provider's private links | None |
| Generator-expression arm that evaluates false | None |
| Alias, forward reference, or late link | Same as the library it resolves to |
| Imported target | None |

CMake evaluates the header closure on the logical library and orders its
compilation after those generators. Object libraries need a bridge to that
closure. Directly compiled libraries rely on CMake ordering them after their
linked libraries; `CMAKE_OPTIMIZE_DEPENDENCIES=ON` removes that ordering for
static libraries.

`llvm_add_library` keeps `COMPILE_ONLY` items out of exports and the install
closure. If you add one with raw `target_link_libraries`, write
`"$<BUILD_LOCAL_INTERFACE:$<COMPILE_ONLY:Lib>>"`, and call
`llvm_add_generated_header_bridge(<library>)` when the library has no
`obj.<library>` object library.

## C API libraries and aggregation

`add_mlir_public_c_api_library` creates an object-enabled MLIR library with the
visibility definitions needed by the C API. Use `add_mlir_aggregate` to build a
shared or static library from such components. `EMBED_LIBS` contribute their
objects; `PUBLIC_LIBS` remain normal exported link dependencies.

Aggregation metadata is exported only for libraries created with
`ENABLE_AGGREGATION`. `MLIR_INSTALL_AGGREGATE_OBJECTS` controls whether the
object libraries needed by an out-of-tree aggregate are installed.

## Tools, installation, and exports

Use `add_mlir_tool` for MLIR command-line tools.

`add_mlir_library` installs and exports its target by default.
`add_mlir_library_install` exposes the same rules for a non-standard library
construction path. `DISABLE_INSTALL` suppresses those rules, while
`INSTALL_WITH_TOOLCHAIN` includes the library when only the toolchain component
is installed.

[addmlir]: https://github.com/llvm/llvm-project/blob/main/mlir/cmake/modules/AddMLIR.cmake
