# Augeas Gnulib Macos X86 64

## Overview

The Augeas Gnulib Macos X86 64 module is the generated portability layer used by the macOS x86_64 build of Augeas inside osquery. It supplies replacement and compatibility headers that sit in front of the platform C library, preserve the system declarations through `include_next`, and add the types, macros, aliases, diagnostics, and declarations expected by Augeas and Gnulib.

The module is generated code and must not be edited manually. Its six generated header families cover locale handling, standard I/O, allocation and temporary-file utilities, file metadata, wall-clock time structures, and general time handling.

## Scope and Build Context

The module is selected for the macOS x86_64 target. It is one member of a platform and architecture matrix; the corresponding Linux and macOS ARM variants follow the same broad Gnulib strategy but are separate generated outputs. This documentation describes only the macOS x86_64 files listed below.

The repository ecosystem snapshot records no pinned upstream or downstream artifact relationship for this module. The snapshot has partial coverage, so that absence does not prove that no external consumer exists.

## Architecture Overview

The headers are wrappers rather than standalone replacements. In the normal include path, each header first imports the operating system header and then adds Gnulib compatibility definitions. Special include guards handle recursive or partial system-header inclusion, while conditional macros decide whether a symbol is passed through, aliased, replaced, or marked with a portability warning.

```mermaid
flowchart TD
    Client["Augeas and osquery C or C++ sources"] --> Include["Generated compatibility header"]
    Include --> System["macOS system header via include_next"]
    Include --> Types["Portable types and structure definitions"]
    Include --> Aliases["Gnulib aliases and replacement declarations"]
    Include --> Diagnostics["Compiler diagnostics and POSIX checks"]
    System --> API["Unified platform-facing API"]
    Types --> API
    Aliases --> API
    Diagnostics --> API
```

## Header Families

Detailed sub-module documentation:

- [Locale Stdio Stdlib](locale_stdio_stdlib/locale_stdio_stdlib.md)
- [Filesystem Metadata](filesystem_metadata/filesystem_metadata.md)
- [Time Compatibility](time_compatibility/time_compatibility.md)

| Header family | Primary responsibility | Core declarations represented |
| --- | --- | --- |
| `lib/locale.h` | Locale categories, locale objects, and locale conversion declarations | `lconv` |
| `lib/stdio.h` | Standard streams, formatted I/O, line input, and allocation-backed output declarations | `obstack` |
| `lib/stdlib.h` | Allocation, temporary files, environment helpers, path canonicalization, and random-state compatibility | `random_data` |
| `lib/sys/stat.h` | File metadata, mode predicates, timestamps, and `stat`-family declarations | `stat`, `timespec` |
| `lib/sys/time.h` | `timeval` and `gettimeofday` compatibility | `timeval` |
| `lib/sys/types.h` | System scalar type normalization, including inode replacement support | `rpl_ino_t` |
| `lib/time.h` | `timespec`, `tm`, time-zone metadata, and the integral `time_t` compile-time assertion | `timespec`, `tm`, `tm_zone`, `__time_t_must_be_integral` |

## Include and Compatibility Flow

```mermaid
sequenceDiagram
    participant Source as "Augeas source"
    participant Wrapper as "Generated Gnulib header"
    participant MacOS as "macOS system header"
    participant Compiler as "C or C++ compiler"

    Source->>Wrapper: Include platform-neutral header
    Wrapper->>MacOS: include_next system declarations
    MacOS-->>Wrapper: Native types and functions
    Wrapper->>Wrapper: Apply guards and compatibility conditions
    Wrapper->>Compiler: Emit aliases, attributes, and warnings
    Compiler-->>Source: Consistent target API
```

## Portability Mechanisms

### System Header Delegation

The wrappers use split include guards and `include_next` so that the native macOS declarations remain authoritative. This is particularly important for recursive inclusion paths and special `__need_*` conventions used by system headers.

### C and C++ Symbol Bridging

The generated headers define `_GL_FUNCDECL_SYS` and `_GL_FUNCDECL_RPL` for system and replacement declarations. `_GL_CXXALIAS_SYS`, `_GL_CXXALIAS_RPL`, and cast variants expose compatible names in an optional `GNULIB_NAMESPACE`. `_GL_CXXALIASWARN` can warn when code directly selects a system symbol instead of the Gnulib-facing alias.

### Diagnostics and Contracts

`_GL_ARG_NONNULL` annotates required pointer arguments when the compiler supports it. `_GL_WARN_ON_USE` and `_GL_WARN_ON_USE_CXX` identify APIs with portability, safety, or large-file limitations. These diagnostics are enabled through generated configuration conditions such as `GNULIB_POSIXCHECK` and `IN_AUGEAS_GNULIB_TESTS`.

## Platform-Specific Behavior

The macOS x86_64 output primarily delegates to native declarations, but it retains compatibility branches for other platforms because the generated headers are based on reusable Gnulib templates. Many branches are disabled in this target by generated `0` and `1` feature decisions. The active macOS-relevant behavior includes:

- Importing `xlocale.h` for older macOS locale definitions.
- Providing locale aliases for `localeconv`, `newlocale`, `duplocale`, and `freelocale` under test conditions.
- Exposing standard stream functions such as `getline`, `getdelim`, formatted input/output, and dynamically allocated formatted output through Gnulib-compatible declarations.
- Normalizing `stat`, `lstat`, mode predicates, permission constants, and timestamp macros.
- Preserving `timeval`, `timespec`, `tm`, and time-zone-related declarations across header combinations.
- Replacing `realpath` and selected environment or error-reporting functions when Augeas Gnulib tests request replacement symbols.

## Core Component Inventory

The module exposes the following generated type and declaration anchors:

- **Locale:** `lconv` from `lib/locale.h`.
- **Standard I/O:** `obstack` from `lib/stdio.h`.
- **Standard library:** `random_data` from `lib/stdlib.h`.
- **File metadata:** `stat` and `timespec` from `lib/sys/stat.h`.
- **Wall-clock time:** `timeval` from `lib/sys/time.h`.
- **System types:** `rpl_ino_t` from `lib/sys/types.h`.
- **Time:** `__time_t_must_be_integral`, `timespec`, `tm`, and `tm_zone` from `lib/time.h`.

These names describe the generated compatibility surface; they are not independent runtime services. Their behavior is determined by preprocessor configuration and the native macOS ABI.

## Data and API Relationships

```mermaid
flowchart LR
    Locale["locale.h: locale state"] --> Format["stdio.h: formatted I/O"]
    Types["sys/types.h: scalar types"] --> Stat["sys/stat.h: file metadata"]
    Types --> Time["time.h: time structures"]
    Time --> SysTime["sys/time.h: timeval and gettimeofday"]
    Stat --> Paths["Augeas file and lens operations"]
    Format --> Paths
    Locale --> Format
    SysTime --> Paths
```

## Maintenance and Regeneration

All files in this module begin with a generated-file warning. Changes should be made to the Augeas or Gnulib inputs and the build-generation process, then regenerated for macOS x86_64. Manual edits would be overwritten and could create differences between the architecture-specific outputs.

When debugging a compile failure, inspect the include order first, then the relevant feature macro (`GNULIB_POSIXCHECK`, `GNULIB_NAMESPACE`, or `IN_AUGEAS_GNULIB_TESTS`), and finally the native macOS declaration being wrapped. Pay particular attention to recursive inclusion and to C versus C++ alias selection.

## Source Files

The generated source files documented here are available in the repository:

- [`lib/locale.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/locale.h)
- [`lib/stdio.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/stdio.h)
- [`lib/stdlib.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/stdlib.h)
- [`lib/sys/stat.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/sys/stat.h)
- [`lib/sys/time.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/sys/time.h)
- [`lib/sys/types.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/sys/types.h)
- [`lib/time.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/time.h)

## Limitations

This module contains headers and declarations, not executable business logic. It does not define an osquery table, service endpoint, persistence layer, or standalone runtime configuration. Its purpose is compile-time and link-time portability for the embedded Augeas dependency on the macOS x86_64 target.
