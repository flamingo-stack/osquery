# Standard Library And Platform Types

The Standard Library And Platform Types module is a generated GNUlib compatibility layer for the Linux x86_64 Augeas integration. It wraps the platform's standard headers, preserves the native declarations through `include_next`, and provides conditional portability definitions for standard-library and filesystem identity types.

The module contains two documented core components:

- `random_data`, a reentrant pseudo-random-generator state structure declared by the generated `<stdlib.h>` replacement when the relevant GNUlib configuration enables it.
- `rpl_ino_t`, a replacement inode type declared by the generated `<sys/types.h>` replacement when distinguishable Windows inode support is enabled.

In the supplied Linux x86_64 configuration, both component definitions are guarded by disabled feature branches. They therefore describe portability capabilities of the generated headers rather than unconditional Linux runtime types.

## Module Context

This module belongs to the `augeas-gnulib-linux-x86_64` generated compatibility set. It sits alongside generated headers for locale and stream I/O, filesystem metadata, and time and clock interfaces. Those neighboring areas are separate concerns: this module focuses on standard-library compatibility and platform-dependent type substitution.

The generated headers are consumed at compile time. They do not provide an independent service, executable, or runtime data store.

```mermaid
flowchart TD
    Build["Augeas GNUlib Linux x86_64 Build"] --> Headers["Generated Compatibility Headers"]
    Headers --> Stdlib["Generated stdlib.h"]
    Headers --> SysTypes["Generated sys/types.h"]
    Stdlib --> Random["random_data Capability"]
    SysTypes --> Inode["rpl_ino_t Capability"]
    Stdlib --> NativeStdlib["Platform stdlib.h"]
    SysTypes --> NativeTypes["Platform sys/types.h"]
```

## Responsibilities

### Standard Library Header Compatibility

The generated `stdlib.h` replacement establishes a split include guard and then includes the next system header in the include search path. This lets GNUlib add compatibility declarations without discarding the native implementation.

It also supplies common portability machinery, including:

- C and C++ linkage declarations through `_GL_EXTERN_C`.
- System and replacement declaration helpers such as `_GL_FUNCDECL_SYS` and `_GL_FUNCDECL_RPL`.
- C++ aliases for native or replacement functions.
- Compiler diagnostics for non-portable APIs through `_GL_WARN_ON_USE` and related macros.
- Non-null parameter annotations through `_GL_ARG_NONNULL` when supported by the compiler.
- Fallback values for `EXIT_SUCCESS` and `EXIT_FAILURE`.
- Conditional declarations and portability warnings for allocation, path, environment, conversion, temporary-file, pseudo-terminal, sorting, and random-number APIs.

Most individual API branches are controlled by generated feature macros. A branch can either expose a replacement, alias a system implementation, or emit a portability warning when `GNULIB_POSIXCHECK` is enabled.

### Random Generator State Compatibility

The `random_data` component represents the state needed by the reentrant random-number functions. When enabled, the generated declaration contains pointers to the front, rear, state, and end positions, together with generator type, degree, and separation values.

The declaration is protected by `GNULIB_defined_struct_random_data`, allowing multiple generated GNUlib headers to coexist without redefining the structure. It depends on fixed-width integer declarations for `int32_t` and can also be sourced from the platform's `<random.h>` when that header already provides the type.

In the supplied file, the structure definition is inside a disabled conditional branch. The component is consequently available as a portability design point, but is not emitted by this exact preprocessor configuration.

### Platform Inode Type Compatibility

The `rpl_ino_t` component is the GNUlib replacement type for `ino_t` when native Windows builds require distinguishable inode support. The generated header supports two modeled representations:

- A two-word structure for a potential 128-bit inode representation.
- An unsigned 64-bit integer representation for a 64-bit inode representation.

The selected replacement would be assigned to `ino_t` with a macro, and `GNULIB_defined_ino_t` would prevent duplicate definitions. `_GL_WINDOWS_STAT_INODES` records the internal feature state.

The supplied Linux x86_64 header places this entire override in a disabled branch guarded by `_WIN32`-specific configuration. Therefore, Linux compilation continues to use the native `ino_t`; `rpl_ino_t` documents the cross-platform path rather than changing the active Linux type.

## Architecture Overview

The module has a deliberately thin layering model. Native headers remain authoritative, while generated GNUlib logic adds declarations, aliases, diagnostics, or type replacements only when feature tests require them.

```mermaid
flowchart LR
    Consumer["Augeas Consumer"] --> Wrapper["Generated GNUlib Wrapper"]
    Wrapper --> IncludeNext["include_next Native Header"]
    Wrapper --> FeatureTests["Generated Feature Tests"]
    FeatureTests --> NativeAlias["Native Declaration or Alias"]
    FeatureTests --> Replacement["Replacement Declaration"]
    FeatureTests --> TypeOverride["Platform Type Override"]
    IncludeNext --> Platform["Compiler Platform Headers"]
    NativeAlias --> Consumer
    Replacement --> Consumer
    TypeOverride --> Consumer
```

## Component Relationships

### Relationship Between `stdlib.h` and `random_data`

The `random_data` definition is part of the generated `<stdlib.h>` compatibility surface. The header's random API declarations use `struct random_data *` in the reentrant variants, including `random_r`, `srandom_r`, `initstate_r`, and `setstate_r`. Whether those declarations and the structure itself are emitted depends on the generated GNUlib feature configuration.

The relationship is declarative rather than an implementation call graph: the header supplies compatible types and prototypes, while the random-number implementation remains in the system C library or another linked implementation.

### Relationship Between `sys/types.h` and `rpl_ino_t`

The `rpl_ino_t` definition belongs to the generated `<sys/types.h>` compatibility surface. If the Windows inode feature is enabled, the header defines the replacement type and maps `ino_t` to it. This allows filesystem metadata code to use a consistent inode representation even where the platform's native type is insufficient.

The active filesystem metadata structures are documented in the sibling filesystem metadata area of the parent generated GNUlib module. This module only defines the type substitution mechanism and does not inspect filesystem records.

## Include And Preprocessor Flow

The generated headers use several layers of conditional compilation. The effective output depends on compiler predefined macros, platform macros, GNUlib feature-test macros, and whether the header is being included for a special internal purpose.

```mermaid
flowchart TD
    Start["Consumer Includes Header"] --> Special{"Special Include Request?"}
    Special -->|"Yes"| NativeOnly["Include Native Header Path"]
    Special -->|"No"| Guard["Enter Split Include Guard"]
    Guard --> Native["include_next Native Header"]
    Native --> Features["Evaluate Feature Macros"]
    Features --> StdFeatures["Configure Standard API Compatibility"]
    Features --> TypeFeatures["Configure Platform Type Compatibility"]
    StdFeatures --> Output["Expose Declarations, Aliases, or Warnings"]
    TypeFeatures --> Output
    Output --> End["Compilation Sees Effective Header Surface"]
```

### Split Include Guards

A normal include guard cannot be placed before `include_next` because the wrapper must first let the next header be found and processed. The generated files therefore use a split pattern:

1. Enter a preliminary guard or marker.
2. Include the next matching system header.
3. Establish the GNUlib guard.
4. Add compatibility declarations and definitions.

This prevents recursive inclusion while retaining the native header's declarations.

### Special Invocation Paths

Both headers recognize special `__need_*` conventions. These paths are used by some system or GNUlib headers that request only a subset of declarations. On native Windows, `sys/types.h` forwards selected requests directly to the next system header for types such as `off_t`, `ssize_t`, and `time_t`.

## Standard API Compatibility Surface

The generated `stdlib.h` includes conditional handling for a broad set of APIs. The most relevant categories are:

| Category | Representative APIs | Compatibility behavior |
| --- | --- | --- |
| Allocation | `malloc`, `calloc`, `realloc`, `reallocarray` | Native aliases or replacement declarations, with portability warnings where configured |
| Paths | `canonicalize_file_name`, `realpath` | Native or replacement declarations with non-null input annotations |
| Temporary files | `mkstemp`, `mkstemps`, `mkostemp`, `mkostemps` | Conditional declarations and portability diagnostics |
| Environment | `setenv`, `unsetenv`, `putenv`, `secure_getenv` | Platform-aware declarations and warning support |
| Character conversion | `mbtowc`, `wctomb` | Native or replacement aliases |
| Random generation | `random`, `srandom`, `random_r`, `srandom_r`, `initstate`, `setstate` | Conditional declarations involving `random_data` |
| Numeric conversion | `atoll`, `strtod`, `strtold`, `strtoll`, `strtoull` | Conditional declarations and portability diagnostics |
| Terminal handling | `grantpt`, `posix_openpt`, `ptsname`, `ptsname_r`, `unlockpt` | Conditional POSIX declarations |
| Process and sorting helpers | `_Exit`, `getloadavg`, `getsubopt`, `qsort_r`, `rpmatch` | Conditional declarations and diagnostics |

The presence of a branch in the generated header does not mean that the branch is active. The literal feature values in the supplied generated file leave many declarations disabled, while selected aliases such as the `canonicalize_file_name`, `malloc`, `mbtowc`, `mkstemp`, and `realpath` compatibility paths remain represented in the generated configuration.

## Invariants And Safety Properties

- Native headers are included before GNUlib additions so platform declarations remain visible.
- Compatibility definitions are protected against duplicate inclusion and duplicate type definitions.
- C++ aliases preserve C linkage for system and replacement functions.
- Non-null annotations are emitted only when compiler support is available.
- Portability warnings are opt-in through generated checks such as `GNULIB_POSIXCHECK` and raw-declaration feature macros.
- The inode replacement does not alter Linux behavior in the supplied configuration because its Windows feature branch is disabled.
- Generated files are marked `DO NOT EDIT`; changes should come from the GNUlib generation and configuration process.

## Build And Maintenance Guidance

### When Adding A Consumer

A consumer should include the normal project header path rather than reaching into the generated file with ad hoc declarations. The wrapper is responsible for selecting the native or replacement declaration appropriate for the configured platform.

When a consumer relies on a portability-sensitive function, maintainers should verify the corresponding GNUlib feature macro and the compiler's effective preprocessor output. Source inspection alone is insufficient because many declarations are controlled by nested conditional branches.

### When Investigating A Type Difference

For inode or other platform type issues, inspect the active values of `_WIN32`, `__CYGWIN__`, `__GLIBC__`, `GNULIB_defined_ino_t`, and the feature switch surrounding the override. On Linux x86_64, the expected result for this generated file is the system `ino_t`, not `rpl_ino_t`.

For random state issues, check whether the platform `<random.h>` already declares `struct random_data`, whether the GNUlib structure branch is enabled, and whether `int32_t` is available before the wrapper is processed.

### Generated Source Boundary

The two files documented here are generated artifacts:

```text
libraries/cmake/source/augeas/gnulib/generated/linux/x86_64/lib/stdlib.h
libraries/cmake/source/augeas/gnulib/generated/linux/x86_64/lib/sys/types.h
```

They should be regenerated rather than edited manually. Any portability change should be made in the GNUlib inputs, feature detection, or generation configuration that produces these files.

## Limitations

This module does not implement random-number generation, memory allocation, path canonicalization, or filesystem metadata collection. It only defines the compile-time interface needed to make those facilities consistently visible across supported platforms.

The supplied component set is specific to the Linux x86_64 generated output. Other generated targets in the module tree, including Linux AArch64 and macOS variants, may select different feature branches or native type behavior. No cross-target equivalence should be assumed without inspecting the corresponding generated header.
