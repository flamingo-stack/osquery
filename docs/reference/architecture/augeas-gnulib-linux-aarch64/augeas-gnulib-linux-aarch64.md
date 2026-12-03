# Augeas Gnulib Linux Aarch64

## Purpose

The Augeas Gnulib Linux Aarch64 module is the generated, architecture-specific portability layer used by the Augeas library bundled with osquery. It supplies replacement system headers under `libraries/cmake/source/augeas/gnulib/generated/linux/aarch64/lib/` and normalizes the declarations, types, feature checks, and compiler diagnostics that Augeas expects on 64-bit ARM Linux.

These files are generated automatically and are marked `DO NOT EDIT`. Their primary role is compile-time compatibility rather than a standalone runtime service. They begin with the host system headers through `include_next`, then add missing definitions, aliases, portability warnings, or replacement declarations when the configured platform requires them.

## Scope And Boundaries

The module covers six header families:

- Locale behavior through `locale.h`.
- Stream and formatted I/O declarations through `stdio.h`.
- Allocation, temporary-file, environment, conversion, and random-state declarations through `stdlib.h`.
- File metadata, permission macros, timestamps, and `stat` declarations through `sys/stat.h`.
- Wall-clock structures and `gettimeofday` declarations through `sys/time.h`.
- Fundamental system types through `sys/types.h`.
- Calendar and clock structures and declarations through `time.h`.

The component inventory contains ten logical type or compatibility definitions. Several are aliases for system-provided types on this target; others are declarations or portability sentinels that become relevant only under particular feature macros. The module does not define an Augeas parsing grammar or expose an osquery table. It supports those higher-level components by making Augeas's C and C++ compilation environment predictable.

## Architecture Overview

The generated headers use a wrapper pattern. A wrapper handles special partial-header inclusion first, imports the native header, and then conditionally contributes Gnulib definitions. C++ alias macros preserve linkage and optionally expose a `GNULIB_NAMESPACE`; warning macros make portability hazards visible without changing normal system behavior when no replacement is needed.

```mermaid
flowchart TD
    Source["Augeas Source"] --> Include["Generated Gnulib Include Path"]
    Include --> Native["Native Linux Aarch64 Header"]
    Native --> Normalize["Gnulib Type And Declaration Normalization"]
    Normalize --> Compile["Augeas Compilation"]
    Normalize --> Diagnostics["Portability Diagnostics"]
    Normalize --> Replacements["Configured Replacement Symbols"]
```

### Header Processing Pattern

Most headers follow this sequence:

1. Detect a partial inclusion request such as `__need_time_t`, `__need_FILE`, or a recursive system-header path.
2. Delegate to the corresponding native header with `include_next` when only the system declaration is safe.
3. Enter a Gnulib-specific include guard.
4. Import prerequisite types such as `stddef.h`, `sys/types.h`, `sys/stat.h`, or `time.h`.
5. Define shared declaration helpers including `_GL_FUNCDECL_RPL`, `_GL_FUNCDECL_SYS`, `_GL_CXXALIAS_SYS`, `_GL_CXXALIAS_RPL`, and `_GL_WARN_ON_USE`.
6. Add target-independent compatibility macros or conditional replacement declarations.
7. Close the wrapper without redefining compatible Linux declarations unnecessarily.

This arrangement is important for Linux Aarch64 because system headers may include one another recursively and because C++ declarations can differ in details such as `va_list`, `restrict`, or the second parameter of `gettimeofday`.

## Component Relationships

```mermaid
flowchart LR
    Types["sys/types.h"] --> Stat["sys/stat.h"]
    Types --> Stdio["stdio.h"]
    Time["time.h"] --> Stat
    Time --> SysTime["sys/time.h"]
    Locale["locale.h"] --> Stdio
    Stdio --> Augeas["Augeas Build"]
    Stat --> Augeas
    SysTime --> Augeas
    Time --> Augeas
    Types --> Augeas
```

The dependency arrows describe header prerequisites, not independently linked libraries. `sys/stat.h` consumes `struct timespec` from the time family and fundamental types from `sys/types.h`. `stdio.h` and `stdlib.h` use common size and stream-related declarations supplied by the native headers and the wrapper helpers. The generated files are selected by the build system for the Linux Aarch64 target.

## Locale Compatibility

### `locale.h`

The `lconv` component represents the locale conversion structure exposed by the wrapped POSIX locale header. The generated file imports the system locale definitions and supplies the Gnulib declaration machinery used for locale functions.

The visible compatibility behavior includes:

- A fallback value for `LC_MESSAGES` when the platform does not define it.
- C and C++ declarations for `localeconv`, `setlocale`, `newlocale`, `duplocale`, and `freelocale` when the corresponding configuration paths are enabled.
- Non-null parameter annotations through `_GL_ARG_NONNULL`.
- Optional compiler warnings through `_GL_CXXALIASWARN` and `GNULIB_POSIXCHECK`.
- A guarded path for platforms whose `struct lconv` is incomplete; that replacement is disabled in the supplied Linux Aarch64 configuration.

On this target, the wrapper generally aliases the native implementations rather than replacing them. The `lconv` component is therefore primarily a type-compatibility anchor for code that consumes locale information.

## Standard I/O Compatibility

### `stdio.h`

The `obstack` component identifies the GNU obstack interface used by optional formatted-output declarations. The generated header also normalizes a broad set of standard and POSIX stream functions, including character I/O, line input, formatted input and output, dynamic formatted strings, and file-position operations.

Important behaviors are:

- Native `stdio.h` is included first, preventing the wrapper from duplicating `FILE`, `size_t`, `off_t`, and `ssize_t` definitions.
- Format attributes such as `_GL_ATTRIBUTE_FORMAT_PRINTF` and `_GL_ATTRIBUTE_FORMAT_SCANF` preserve compiler checking for variadic functions.
- `getline` and `getdelim` are declared through the configured system path and receive C++ alias and warning handling.
- `fread`, `fwrite`, `fgetc`, `fputc`, `fgets`, `fputs`, `getc`, `getchar`, `putc`, `putchar`, and `puts` are exposed with non-null annotations and system aliases.
- `asprintf` and `vasprintf` are covered by the generated declarations when enabled by the configured feature set.
- Unsafe or non-portable functions, including `gets`, `fseek`, `ftell`, and selected POSIX extensions, can produce diagnostics under `GNULIB_POSIXCHECK`.
- Obstack formatted output is represented by the `obstack` component, although the supplied configuration leaves the optional `obstack_printf` and `obstack_vprintf` block disabled.

The result is a compile-time contract that keeps variadic calls type-checked while allowing Augeas code to compile against the native Linux implementation.

## Allocation, Environment, And Random-State Compatibility

### `stdlib.h`

The `random_data` component represents the reentrant random-number generator state structure used by the GNU random-family declarations. In the supplied configuration, the local structure definition is guarded and disabled because the native Linux headers provide the relevant declarations. The component remains part of the generated interface so that code can safely refer to the expected type when the relevant feature path is enabled.

The wrapper also covers:

- `EXIT_SUCCESS` and `EXIT_FAILURE` normalization.
- Allocation aliases and diagnostics for `malloc` and `realloc`.
- Path canonicalization through `canonicalize_file_name` and `realpath`.
- Secure and ordinary environment access, including `setenv`, `putenv`, and `unsetenv` in test-enabled paths.
- Temporary-file creation through `mkstemp`, with related temporary APIs guarded by feature tests.
- Multibyte and wide-character conversion declarations such as `mbtowc` and `wctomb`.
- Random-family declarations such as `random`, `srandom`, `initstate`, `setstate`, and their reentrant variants when configured.
- Compiler attributes such as `_Noreturn` and `_GL_ATTRIBUTE_PURE`.

This header is deliberately conservative: it uses the system implementation on Linux Aarch64 when available and only declares replacements or warnings where configuration indicates a portability issue.

## File Metadata And Permissions

### `sys/stat.h`

The `stat` and `timespec` components anchor file metadata and timestamp compatibility. The wrapper imports `sys/types.h` for `dev_t`, `ino_t`, `mode_t`, and related types, imports `time.h` for `struct timespec`, and then imports the native `sys/stat.h`.

The compatibility surface includes:

- Definitions for file-kind predicates such as `S_ISBLK`, `S_ISCHR`, `S_ISDIR`, `S_ISFIFO`, `S_ISLNK`, `S_ISREG`, and `S_ISSOCK` when the native header does not provide them.
- Fallback permission bits including `S_IRUSR`, `S_IWUSR`, `S_IXUSR`, group and other variants, and aggregate masks.
- Fallback values for `S_ISUID`, `S_ISGID`, `S_ISVTX`, `UTIME_NOW`, and `UTIME_OMIT`.
- C++ aliases and optional portability diagnostics for `fstat`, `fstatat`, `lstat`, `mkdir`, `stat`, and timestamp-update functions.
- A guarded Windows-oriented `struct stat` and inode replacement path, which is inactive for the Linux Aarch64 build.

On Linux Aarch64, the native `struct stat` and `stat` implementation remain authoritative. The generated wrapper makes the surrounding macros and declarations stable for portable Augeas code.

## Wall-Clock Compatibility

### `sys/time.h`

The `timeval` component represents the `struct timeval` used by `gettimeofday`. The wrapper handles recursive inclusion patterns found on several operating systems, imports the native header, and supplies a fallback `struct timeval` only when the configuration says the system definition is absent or incomplete.

The generated declaration for `gettimeofday` uses a portable second-parameter type and then applies `_GL_CXXALIAS_SYS_CAST` where the native system declaration uses a more specific type such as `struct timezone *`. This avoids a C++ signature mismatch while preserving the native function at link time.

The wrapper also guards declarations that can be accidentally obtained from networking headers on non-Linux systems. Those Windows-specific hiding rules are inactive for this target.

## Fundamental System Types

### `sys/types.h`

The `rpl_ino_t` component is the Gnulib replacement inode type used by the optional distinguishable-inodes path. The supplied Linux Aarch64 configuration does not enable the native-Windows inode override, so the host `ino_t` remains in use.

The wrapper still provides an important boundary:

- It delegates special `__need_*` requests to the native header.
- It protects against recursive inclusion while importing the system definitions.
- It documents the optional 64-bit or extended inode replacement path without enabling it on Linux.
- It avoids unnecessary definitions of `off_t`, `dev_t`, and `ino_t` when the Linux system headers already provide them.

## Calendar And Clock Compatibility

### `time.h`

The `__time_t_must_be_integral`, `timespec`, `tm`, and `tm_zone` components cover the calendar and clock types used by the rest of the portability layer.

The wrapper provides or validates:

- `struct timespec` when a host system lacks a suitable definition.
- A compile-time `__time_t_must_be_integral` bit-field sentinel reflecting the POSIX requirement that `time_t` be integral.
- The native `struct tm` and its optional timezone extension `tm_zone`.
- Conditional declarations and aliases for `nanosleep`, timezone functions, conversion functions, formatting functions, and UTC conversion functions.
- Portability warnings for unsafe formatting functions such as `asctime`, `asctime_r`, `ctime`, and `ctime_r` when `GNULIB_POSIXCHECK` is enabled.

The supplied Linux Aarch64 file leaves the fallback `struct timespec` definition disabled and relies on the native type. The sentinel remains a compile-time compatibility mechanism rather than a runtime object.

## Compile-Time Data Flow

```mermaid
sequenceDiagram
    participant Augeas as "Augeas Translation Unit"
    participant Wrapper as "Generated Gnulib Wrapper"
    participant System as "Linux Aarch64 System Header"
    participant Compiler as "C or C++ Compiler"

    Augeas->>Wrapper: Include locale, I/O, time, or file header
    Wrapper->>System: include_next native header
    System-->>Wrapper: Native types and declarations
    Wrapper->>Wrapper: Apply feature macros and aliases
    Wrapper->>Compiler: Emit declarations and diagnostics
    Compiler-->>Augeas: Compile portable Augeas code
```

## Configuration And Conditional Behavior

The generated headers are heavily controlled by preprocessor state. The most significant controls are:

- `IN_AUGEAS_GNULIB_TESTS`, which enables declarations used by Gnulib's test configuration.
- `GNULIB_NAMESPACE`, which enables C++ namespace aliases.
- `GNULIB_POSIXCHECK`, which turns portability hazards into compiler warnings.
- `HAVE_RAW_DECL_*`, which indicates that a native declaration is available before warning instrumentation is applied.
- `GNULIB_defined_*`, which prevents multiple generated headers from defining the same compatibility type.
- Compiler and platform macros such as `__GNUC__`, `__GLIBC__`, `_WIN32`, `__APPLE__`, and `__MINGW32__`.

Many branches visibly contain `0` or `1` generated feature results. Those constants are configuration output, not unfinished implementation. They determine whether a replacement, fallback type, alias, or warning is active for the build that produced the file.

## Error Handling And Diagnostics

This module does not handle runtime errors directly. Instead, it improves compile-time feedback and preserves the system functions' normal runtime error contracts. The principal mechanisms are:

- `_GL_ARG_NONNULL`, which communicates required non-null arguments to supported compilers.
- `_GL_WARN_ON_USE` and `_GL_WARN_ON_USE_CXX`, which flag portability traps without changing function behavior.
- `_GL_CXXALIAS_SYS` and `_GL_CXXALIAS_SYS_CAST`, which reconcile C++ declarations with native C linkage.
- Replacement declarations using the `rpl_` prefix when a configured Gnulib implementation must stand in for a system function.

Developers should treat compiler warnings from `GNULIB_POSIXCHECK` as portability guidance. They should not edit the generated headers to silence them; the source configuration or Gnulib generation inputs are the appropriate place for such changes.

## Maintenance Notes

- Do not edit these generated files directly.
- Preserve the Linux Aarch64 output separately from the Linux x86_64 and macOS variants; similar header families do not imply identical ABI details.
- When changing Augeas's portability requirements, update the generator inputs and regenerate all affected targets.
- Validate both C and C++ compilation because the wrapper contains C++ namespace aliases, warning declarations, and function-pointer casts.
- Pay particular attention to changes involving `struct stat`, `struct timespec`, `struct timeval`, `time_t`, `ino_t`, `va_list`, and variadic format attributes.
- Compare generated output across architectures when reviewing a portability change, but do not assume that a difference is an error without checking the target system ABI.

## Summary

The Augeas Gnulib Linux Aarch64 module is a generated compatibility boundary between Augeas and Linux system headers. Its core components represent locale, stream, allocation, file metadata, wall-clock, fundamental-type, and calendar structures. On the target platform, the wrappers generally preserve native implementations while supplying consistent declarations, compiler annotations, C++ aliases, fallback macros, and optional diagnostics. This lets the Augeas codebase use a portable source interface without embedding platform-specific header logic throughout the library.