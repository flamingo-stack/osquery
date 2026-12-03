# Augeas Gnulib Linux X86 64

## Overview

The Augeas Gnulib Linux X86 64 module is the generated, Linux X86 64-specific portability layer bundled with Augeas in osquery. It supplies replacement-compatible system headers and type declarations that let Augeas code compile against a predictable POSIX and GNU-like interface while retaining the host system implementation where it is sufficient.

The generated headers are not application logic and are marked `DO NOT EDIT`. They wrap the platform headers with `#include_next`, add missing declarations or compatibility macros when configuration requires them, and expose compiler diagnostics for APIs that are not portable. On the current Linux X86 64 configuration, most replacement branches are disabled and the wrappers primarily forward to the native Linux and glibc definitions.

## Module Boundary

The module is located under `libraries/cmake/source/augeas/gnulib/generated/linux/x86_64/lib`. Its core surface consists of seven generated header families:

- `locale.h`: locale categories and locale conversion declarations.
- `stdio.h`: standard stream I/O, formatted I/O diagnostics, and the `obstack` declaration surface.
- `stdlib.h`: allocation, temporary-file, path, environment, and random-number interfaces.
- `sys/stat.h`: file metadata types, permission predicates, and filesystem operation declarations.
- `sys/time.h`: `timeval` and `gettimeofday` compatibility.
- `sys/types.h`: platform type normalization, including the replacement inode type used by some configurations.
- `time.h`: `timespec`, `tm`, timezone-related types, and time API portability checks.

The component list identifies representative types and declarations rather than a separately linked runtime library. The headers become part of the Augeas compilation environment through the build's generated include paths.

## Architecture Overview

```mermaid
flowchart TD
    Consumer["Augeas Source"] --> IncludePath["Generated Include Path"]
    IncludePath --> Locale["Locale Wrapper"]
    IncludePath --> Stdio["Standard I/O Wrapper"]
    IncludePath --> Stdlib["Standard Library Wrapper"]
    IncludePath --> Stat["File Metadata Wrapper"]
    IncludePath --> SysTime["System Time Wrapper"]
    IncludePath --> SysTypes["System Types Wrapper"]
    IncludePath --> Time["Time Wrapper"]
    Locale --> Native["Linux and glibc Headers"]
    Stdio --> Native
    Stdlib --> Native
    Stat --> Native
    SysTime --> Native
    SysTypes --> Native
    Time --> Native
```

Each wrapper follows the same broad sequence:

1. Detect special recursive-include requests made by the system headers.
2. Include the next host header using `#include_next`.
3. Define a generated include guard.
4. Supply missing types, macros, declarations, aliases, or warnings selected by configuration macros.
5. Preserve C and C++ compatibility through `_GL_*` declaration and alias helpers.

## How Portability Is Applied

The generated headers distinguish between system declarations and replacement declarations. `_GL_FUNCDECL_SYS` describes the host function, while `_GL_FUNCDECL_RPL` describes an Augeas Gnulib replacement. `_GL_CXXALIAS_SYS`, `_GL_CXXALIAS_RPL`, and their cast variants make those choices usable from C++ without unnecessarily changing the global namespace.

Non-null requirements are expressed with `_GL_ARG_NONNULL` when supported by the compiler. `_GL_WARN_ON_USE` and `_GL_CXXALIASWARN` produce compile-time guidance for APIs with portability, large-file, or safety concerns. These diagnostics are generally activated by `GNULIB_POSIXCHECK`; test-only declarations are guarded by `IN_AUGEAS_GNULIB_TESTS`.

On Linux X86 64, the generated conditions generally select native system aliases. That does not make the headers redundant: they preserve a stable include contract, keep the same generated interface available across supported hosts, and retain portability behavior if configuration changes.

## Header Families

The module is split into four documented sub-modules. Each child page gives the focused component responsibilities while this parent page retains the cross-header architecture.

### Locale And Stream I/O

The [Locale and Stream I/O](augeas-gnulib-linux-x86_64/locale_and_stream_io/locale_and_stream_io.md) sub-module documents the locale and standard-I/O wrappers. Together they cover `struct lconv`, locale lifecycle declarations, formatted input and output, line-oriented input, allocation-backed formatting, and the `struct obstack` interface marker.

### Standard Library And Platform Types

The [Standard Library and Platform Types](augeas-gnulib-linux-x86_64/standard_library_and_platform_types/standard_library_and_platform_types.md) sub-module documents `stdlib.h` and `sys/types.h`. It explains how allocation, path canonicalization, temporary files, environment operations, multibyte conversion, random-state declarations, and optional inode normalization are exposed.

### Filesystem Metadata

The [Filesystem Metadata](augeas-gnulib-linux-x86_64/filesystem_metadata/filesystem_metadata.md) sub-module documents `sys/stat.h`. It covers `struct stat`, `struct timespec` dependencies, file-kind and permission macros, symbolic-link behavior, and the declaration policy for `stat`, `lstat`, and related operations.

### Time And Clock Interfaces

The [Time and Clock Interfaces](augeas-gnulib-linux-x86_64/time_and_clock_interfaces/time_and_clock_interfaces.md) sub-module documents `sys/time.h` and `time.h`. It describes `struct timeval`, `struct timespec`, `struct tm`, `tm_zone`, the `time_t` integral-type assertion, and the `gettimeofday` and test-only sleep declarations.

## Data And Control Flow

```mermaid
sequenceDiagram
    participant Source as "Augeas Source"
    participant Wrapper as "Generated Header"
    participant Host as "Host Header"
    participant Compiler

    Source->>Wrapper: Include POSIX or GNU header
    Wrapper->>Host: Include next system header
    Host-->>Wrapper: Native types and declarations
    Wrapper->>Wrapper: Apply configured aliases and guards
    Wrapper->>Wrapper: Add portability diagnostics
    Wrapper-->>Compiler: Unified compile-time interface
    Compiler-->>Source: Compile Augeas code for Linux X86 64
```

## Component Inventory

| Header | Core components | Responsibility |
|---|---|---|
| `locale.h` | `lconv` | Locale conversion structure and locale API compatibility. |
| `stdio.h` | `obstack` | Stream I/O declarations, format attributes, and obstack-facing declarations. |
| `stdlib.h` | `random_data` | Reentrant random-state structure and standard-library compatibility. |
| `sys/stat.h` | `stat`, `timespec` | File metadata declarations and filesystem mode/type macros. |
| `sys/time.h` | `timeval` | Wall-clock time representation and `gettimeofday` compatibility. |
| `sys/types.h` | `rpl_ino_t` | Optional replacement inode type for platform configurations that need it. |
| `time.h` | `__time_t_must_be_integral`, `timespec`, `tm`, `tm_zone` | Time structures, type assertions, and time API compatibility. |

## Maintenance Notes

- Treat all files in this module as generated artifacts. Modify the Augeas Gnulib generation inputs or configuration rather than editing these headers directly.
- Preserve the `#include_next` and split-guard structure. It prevents recursive inclusion from corrupting declarations supplied by glibc and related headers.
- When changing feature-selection macros, verify both ordinary compilation and `IN_AUGEAS_GNULIB_TESTS` paths. Test-only branches intentionally expose additional replacement declarations.
- Check C and C++ builds separately. The alias wrappers and cast variants exist specifically because host declarations can differ in C++ contexts.
- Recheck large-file diagnostics when changing file-position APIs. The generated headers explicitly warn about `fseek` and `ftell` limitations on 32-bit hosts even though this module targets Linux X86 64.

## Scope And Limitations

This documentation describes the generated header surface represented by the supplied core components. It does not claim that every conditional function implementation is enabled in the current build. A declaration shown in a generated header can be present only for portability checks, test compilation, or a configuration branch that is inactive on Linux X86 64.
