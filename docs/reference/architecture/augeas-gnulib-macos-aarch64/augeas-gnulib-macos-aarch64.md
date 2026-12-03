# Augeas Gnulib Macos Aarch64

## Overview

The Augeas Gnulib Macos Aarch64 module is the generated, platform-specific portability layer used by the Augeas dependency in the osquery build for 64-bit Apple platforms. It supplies wrapper headers under `libraries/cmake/source/augeas/gnulib/generated/macos/aarch64/lib/` and normalizes selected C and POSIX interfaces before Augeas code consumes them.

The files are generated automatically and should not be edited by hand. Their primary design is additive: each wrapper delegates to the platform header with `include_next`, then supplies missing declarations, compatibility macros, replacement-function mappings, C++ aliases, and portability diagnostics where the configured Augeas Gnulib modules require them.

## Role In The Build

This module is a target-specific slice of Augeas Gnulib. The same portability concerns are represented by the corresponding Linux and macOS x86_64 variants in the module tree, but this module is compiled for macOS AArch64 and therefore follows Apple header behavior, Apple feature availability, and AArch64 ABI assumptions.

The module does not provide a standalone runtime service or an osquery SQL table. It participates at compile time and link time by making Augeas source portable across host C libraries and by redirecting selected calls to Gnulib replacements such as `rpl_stat`, `rpl_mkstemp`, `rpl_realpath`, `rpl_gettimeofday`, and time conversion replacements.

## Architecture Overview

```mermaid
flowchart LR
    Source["Augeas Source"] --> Include["Generated Gnulib Headers"]
    Include --> System["macOS AArch64 System Headers"]
    Include --> Compat["Gnulib Compatibility Declarations"]
    Compat --> Replacement["Replacement Symbols"]
    System --> Compile["Portable Compilation"]
    Replacement --> Compile
    Compile --> Runtime["Augeas Runtime"]
```

The wrappers are layered rather than independent:

- `sys/types.h` establishes foundational types used by filesystem and time headers.
- `time.h` supplies time structures and time-related declarations.
- `sys/stat.h` builds on `sys/types.h` and `time.h` for filesystem metadata and timestamps.
- `sys/time.h` provides `timeval` and the `gettimeofday` interface.
- `locale.h`, `stdio.h`, and `stdlib.h` normalize standard-library declarations and portability checks.

## Header Inventory

| Header | Core Components | Primary Responsibility |
| --- | --- | --- |
| `lib/locale.h` | `lconv` | Locale categories, `locale_t` support, and locale API aliases. |
| `lib/stdio.h` | `obstack` | Standard I/O declarations, formatted I/O attributes, line input, and portability diagnostics. |
| `lib/stdlib.h` | `random_data` | Allocation, temporary-file, environment, path, and random-state interfaces. |
| `lib/sys/stat.h` | `stat`, `timespec` | File metadata, mode macros, timestamp constants, and filesystem replacements. |
| `lib/sys/time.h` | `timeval` | Wall-clock time structure and `gettimeofday` replacement mapping. |
| `lib/sys/types.h` | `rpl_ino_t` | Foundational system types and optional inode compatibility definitions. |
| `lib/time.h` | `__time_t_must_be_integral`, `timespec`, `tm`, `tm_zone` | Time structures, time type validation, and time conversion declarations. |

## Include And Compatibility Strategy

Each wrapper uses a split include guard around `include_next`. This allows the generated header to obtain the native macOS declaration first and then add Gnulib definitions without recursively replacing the system header. Special `__need_*` paths preserve the partial-header inclusion conventions used by libc headers.

The generated headers also define shared Gnulib declaration helpers, including:

- `_GL_FUNCDECL_SYS` for system-provided declarations.
- `_GL_FUNCDECL_RPL` for declarations of `rpl_` replacement functions.
- `_GL_CXXALIAS_SYS` and `_GL_CXXALIAS_RPL` for C++ namespace aliases.
- `_GL_CXXALIASWARN` and `_GL_WARN_ON_USE` for portability diagnostics.
- `_GL_ARG_NONNULL` for compiler-visible non-null parameter contracts.

When a replacement is active, a public name can be mapped to an `rpl_` symbol with a preprocessor definition. When the native implementation is acceptable, the wrapper preserves the system function and exposes a compatible alias. This lets the same Augeas source compile against different platform capabilities.

## Locale Support

`lib/locale.h` exposes the `lconv` component and includes Apple’s `xlocale.h` compatibility path for locale types. It defines `LC_MESSAGES` when the platform does not provide it and aliases locale functions through the Gnulib C++ compatibility layer.

The generated configuration enables test-facing declarations for `setlocale`, `newlocale`, `duplocale`, and `freelocale`. These declarations retain system implementations in this target while still providing consistent signatures and warnings. The `lconv` structure is recognized as the platform locale representation rather than being replaced by the disabled fallback structure in the generated header.

## Standard I/O Support

`lib/stdio.h` wraps the native standard I/O header and adds compiler attributes for formatted input and output. These attributes allow the compiler to validate format strings for functions such as `fprintf`, `fscanf`, `vfprintf`, and `vprintf`.

The active interfaces include:

- Character and stream operations such as `fgetc`, `fputc`, `fread`, `fwrite`, `getc`, `getchar`, `putc`, `putchar`, `puts`, and related aliases.
- Dynamic line input through Gnulib replacements for `getdelim` and `getline`.
- Dynamic formatted output through the configured `asprintf` and `vasprintf` declarations.
- Test-facing replacement mappings for `fdopen` and `perror`.
- Portability warnings for unsafe or platform-sensitive APIs, including `gets`, `fseek`, `ftell`, and selected POSIX stream operations.

The `obstack` component represents the GNU obstack declaration boundary used by optional formatted-obstack APIs. Those APIs are conditionally disabled in this generated configuration, so the component documents the guarded declaration rather than an active replacement implementation.

## Standard Library And Temporary Files

`lib/stdlib.h` supplies the `random_data` component boundary and normalizes standard-library declarations. The random-state structure fallback is disabled for this target because the generated configuration expects the platform or included headers to provide the required definition when used.

The active portability behavior is concentrated around filesystem and environment operations:

- `mkstemp` is redirected to `rpl_mkstemp`, providing a Gnulib-compatible temporary-file contract.
- `realpath` is redirected to `rpl_realpath`.
- Test-facing mappings cover `putenv`, `setenv`, and `unsetenv`.
- `malloc` and multibyte conversion declarations receive consistent aliases and diagnostics.
- The header imports `unistd.h` where macOS historically declares temporary-file interfaces.

The temporary-file replacement requires a template ending in six `X` characters, creates the file atomically, and returns a file descriptor or an error. Callers should treat the template storage as mutable, as required by the underlying interface.

## Filesystem Metadata

`lib/sys/stat.h` is the largest filesystem compatibility surface. It imports native type and time definitions, then fills gaps in file-mode macros and timestamp constants. The `stat` component is the declaration and replacement boundary for file metadata queries; `timespec` represents nanosecond-resolution timestamp data shared with `time.h`.

The wrapper provides or normalizes:

- File-kind predicates such as `S_ISREG`, `S_ISDIR`, `S_ISLNK`, `S_ISFIFO`, and `S_ISSOCK`.
- Permission constants including `S_IRUSR`, `S_IWUSR`, `S_IXUSR`, and their group and other variants.
- Timestamp constants `UTIME_NOW` and `UTIME_OMIT`.
- A replacement mapping for `lstat` through `rpl_lstat`.
- A replacement mapping for `mkdir` through `rpl_mkdir`.
- A replacement declaration and macro dispatch for `stat` through `rpl_stat`.
- Test-facing declarations for `fstat`.

These mappings ensure that Augeas code sees stable signatures even when native declarations differ. The wrapper does not redefine the native `struct stat` for macOS AArch64; the platform structure remains authoritative.

## Wall-Clock Time

`lib/sys/time.h` defines the `timeval` component boundary and normalizes the `gettimeofday` interface. The active configuration maps `gettimeofday` to `rpl_gettimeofday`, while preserving the expected two-argument signature with a `struct timeval` result and an optional second argument.

The wrapper protects against recursive inclusion patterns found in BSD-derived system headers and preserves C linkage around time declarations. This is important for Augeas C and C++ translation units that include system networking or selection headers alongside time APIs.

## Time Types And Conversion

`lib/time.h` supplies the `timespec` and `tm` component boundaries and validates the POSIX requirement that `time_t` be integral through `__time_t_must_be_integral`. The `tm_zone` component records the timezone field associated with the platform’s broken-down time representation.

The active mappings include:

- `localtime` to `rpl_localtime`.
- `gmtime` to `rpl_gmtime`.
- Test-facing replacement declarations for `nanosleep`.

Other time APIs, including `mktime`, `strftime`, `strptime`, `timegm`, and reentrant conversion functions, remain guarded by generated feature conditions. They are available only when the corresponding Gnulib module or portability-check configuration requests them.

## Data Flow For A Portability Call

```mermaid
sequenceDiagram
    participant Augeas as "Augeas Translation Unit"
    participant Wrapper as "Generated Gnulib Header"
    participant Native as "macOS AArch64 Header"
    participant Rpl as "Gnulib Replacement"

    Augeas->>Wrapper: Include standard or POSIX header
    Wrapper->>Native: include_next native declaration
    Wrapper->>Wrapper: Apply aliases and feature guards
    alt Replacement is enabled
        Wrapper->>Rpl: Map public symbol to rpl_ symbol
        Rpl-->>Augeas: Portable behavior
    else Native implementation is used
        Native-->>Augeas: System declaration and implementation
    end
```

## Component Reference

### Locale Components

- `lconv` — Native locale-conversion structure exposed through `locale.h`.

### Standard I/O Components

- `obstack` — Forward declaration boundary for GNU obstack-based output interfaces in `stdio.h`.

### Standard Library Components

- `random_data` — Random-state structure boundary used by the guarded reentrant random APIs in `stdlib.h`.

### Filesystem Components

- `stat` — File metadata declaration and replacement dispatch in `sys/stat.h`.
- `timespec` — High-resolution timestamp structure consumed by filesystem timestamp APIs.
- `rpl_ino_t` — Optional replacement inode type declared by `sys/types.h`; the active macOS configuration leaves the native inode type unchanged.

### Time Components

- `timeval` — Seconds and microseconds wall-clock result structure used by `gettimeofday`.
- `tm` — Broken-down calendar-time structure supplied by the native time header.
- `tm_zone` — Timezone representation associated with the broken-down time implementation.
- `__time_t_must_be_integral` — Compile-time conformance structure that rejects floating-point `time_t` representations.

## Build And Maintenance Considerations

- Treat all files in this module as generated artifacts. Update the Augeas Gnulib generation inputs rather than editing these headers directly.
- Keep the macOS AArch64 directory aligned with the corresponding generated target variants, while preserving target-specific feature results.
- Test both C and C++ consumers because the headers contain C-linkage declarations and optional C++ namespace aliases.
- Pay particular attention to macro replacement boundaries for `stat`, `lstat`, `mkdir`, `mkstemp`, `realpath`, `gettimeofday`, `localtime`, and `gmtime`.
- Validate include order with Apple headers that transitively include `sys/time.h`, `sys/types.h`, or `time.h`.
- Preserve non-null annotations and format attributes when changing generated configuration, since they affect diagnostics and ABI-visible declarations.

## Limitations And Scope

This documentation describes the generated headers and core component boundaries supplied in the module tree. It does not claim that every guarded function is enabled at runtime: many declarations are controlled by `IN_AUGEAS_GNULIB_TESTS`, `GNULIB_POSIXCHECK`, feature-test macros, or generated `0` and `1` configuration values. The module’s responsibility is portability at the header and symbol-selection boundary; actual replacement implementations are supplied elsewhere in the Augeas build when enabled.
