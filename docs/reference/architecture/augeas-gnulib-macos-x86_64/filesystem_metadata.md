# Filesystem Metadata

The Filesystem Metadata module documents the generated Augeas Gnulib compatibility headers that normalize filesystem metadata types, declarations, and mode predicates for the macOS `x86_64` build. It is a portability layer rather than an osquery table or service: it adapts the platform-provided `sys/stat.h` and `sys/types.h` interfaces so code can use filesystem metadata APIs with predictable declarations and compatibility behavior.

The module contains three core components in two generated headers:

- `stat`, the declaration and portability wrapper for the filesystem status operation.
- `timespec`, the timestamp structure used by filesystem metadata APIs.
- `rpl_ino_t`, the Gnulib replacement inode type used when a platform requires an alternate inode representation.

The headers are generated artifacts and explicitly marked `DO NOT EDIT`. Changes should be made in the Augeas/Gnulib generation or configuration inputs, then regenerated for each target platform.

## Module Scope

Filesystem Metadata belongs to the `augeas-gnulib-macos-x86_64` generated library family. Its immediate sibling generated modules include locale and standard-library compatibility definitions and time compatibility definitions, but this module is limited to filesystem status structures, inode types, file-kind predicates, permission constants, and related declarations.

The available source files are:

- [`sys/stat.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/sys/stat.h)
- [`sys/types.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/sys/types.h)

## Architectural Role

The module sits between osquery or Augeas code and the native C library headers. Each generated header first includes the platform header with `include_next`, then adds definitions or declarations that are absent, inconsistent, or conditionally required by the portability configuration.

```mermaid
flowchart TD
    Consumer["Augeas or osquery C and C++ code"] --> Wrapper["Generated Gnulib compatibility headers"]
    Wrapper --> StatHeader["sys/stat.h compatibility layer"]
    Wrapper --> TypesHeader["sys/types.h compatibility layer"]
    StatHeader --> NativeStat["Native system sys/stat.h"]
    TypesHeader --> NativeTypes["Native system sys/types.h"]
    StatHeader --> MetadataAPI["stat, lstat, fstat, and metadata macros"]
    TypesHeader --> InodeType["ino_t and rpl_ino_t type compatibility"]
```

The wrapper is intentionally conservative. Most optional replacements in the generated file are disabled by configuration, while the active configuration supplies declarations and aliases only where the generated portability contract requires them.

## Component Inventory

| Component | Header | Responsibility | Active Behavior |
|---|---|---|---|
| `stat` | `lib/sys/stat.h` | Declares the filesystem status operation and provides the configured replacement mapping | Declares `stat(const char *, struct stat *)`; the generated configuration maps calls to `rpl_stat` through the portability layer |
| `timespec` | `lib/sys/stat.h` | Supplies the timestamp structure required by status and timestamp APIs | Imports the platform definition through `time.h` and uses it in the `sys/stat.h` interface |
| `rpl_ino_t` | `lib/sys/types.h` | Provides a replacement inode type for configurations that need distinguishable or wider inode values | The replacement block is disabled in this generated configuration, so the native `ino_t` remains authoritative |

## Header Initialization

Both headers use compiler and include-guard techniques appropriate for system compatibility headers:

1. GCC is told to treat the generated header as a system header when supported.
2. Special `__need_*` invocations are forwarded to the native header where required by platform headers.
3. The native header is included with `include_next`, preventing the wrapper from recursively including itself.
4. A split include guard allows the wrapper to coexist with the system header's own guard.
5. Gnulib declarations and compatibility macros are added only after the native definitions are available.

```mermaid
flowchart TD
    Include["Consumer includes a filesystem header"] --> NeedCheck{"Special __need request?"}
    NeedCheck -->|"Yes"| Forward["Forward to the native header"]
    NeedCheck -->|"No"| Guard["Enter generated include guard"]
    Guard --> Native["include_next native header"]
    Native --> Definitions["Add Gnulib types, declarations, and macros"]
    Definitions --> Ready["Expose portable filesystem metadata interface"]
    Forward --> Ready
```

## `sys/stat.h` Compatibility Layer

### Native Header Composition

The generated `sys/stat.h` includes `sys/types.h` for types such as `nlink_t` and includes `time.h` for `struct timespec`. It then forwards to the native `sys/stat.h` before supplying compatibility definitions. This preserves native behavior while filling portability gaps.

The wrapper also embeds the Gnulib declaration helpers used throughout the file. These helpers support C linkage, C++ aliases, replacement declarations, and compiler warnings for APIs that are known portability traps.

### File-Type Predicates

The header ensures that file-type predicates are available even when the native platform does not define every optional file-kind constant. Predicates include:

- `S_ISBLK` for block devices.
- `S_ISCHR` for character devices.
- `S_ISDIR` for directories.
- `S_ISFIFO` for FIFOs.
- `S_ISLNK` for symbolic links.
- `S_ISREG` for regular files.
- `S_ISSOCK` for sockets.

When a corresponding `S_IF*` constant is unavailable, the generated fallback predicate evaluates to false. This gives callers a stable compile-time interface without claiming support for a file kind that the target platform cannot represent.

The same pattern supplies zero-valued fallbacks for less common platform-specific predicates such as doors, ports, message queues, semaphores, shared memory, and whiteouts.

### Permission And Timestamp Constants

The header supplies fallback values for common permission and special-mode constants when the native header does not define them. These include user, group, and other read, write, and execute bits, aggregate permission masks, set-user-ID, set-group-ID, and the sticky bit.

It also defines `UTIME_NOW` and `UTIME_OMIT` when they are absent. These values support APIs that update file timestamps while preserving or selecting the current timestamp.

### Metadata Function Declarations

The generated configuration provides declarations and aliases for filesystem metadata functions through Gnulib macros. The principal active path is `stat`, while related functions such as `fstat`, `fstatat`, `lstat`, `futimens`, and `utimensat` have conditional portability branches in the generated source.

The active `stat` path:

1. Selects the configured replacement mapping where required.
2. Declares the function with C linkage.
3. Marks the path and output structure parameters as non-null when compiler support permits.
4. Makes the declaration available to C++ through the Gnulib alias machinery.

The active `lstat` path similarly selects a replacement implementation when the generated configuration requires one. On platforms without symbolic-link support, the source contains a fallback strategy that can map `lstat` to `stat`; the generated macOS configuration retains the replacement-oriented branch.

```mermaid
sequenceDiagram
    participant Consumer as Consumer Code
    participant Wrapper as sys/stat.h Wrapper
    participant Native as Native libc
    participant Replacement as Gnulib Replacement
    Consumer->>Wrapper: Include stat declarations
    Wrapper->>Native: Include native sys/stat.h
    Wrapper-->>Consumer: Expose struct stat and stat declaration
    Consumer->>Replacement: Invoke configured stat mapping
    Replacement->>Native: Obtain filesystem metadata
    Native-->>Consumer: Return status and metadata fields
```

## `sys/types.h` Compatibility Layer

### Inode Type Support

The `sys/types.h` wrapper addresses platform differences in `off_t`, `dev_t`, and `ino_t`. The source contains conditional support for large-file offsets and distinguishable inode values on native Windows targets. In the generated macOS `x86_64` configuration, those replacement blocks are disabled.

The documented `rpl_ino_t` component is therefore a capability in the generated portability template, not an active replacement in this particular target configuration. If configuration changes enable distinguishable inode support, the header can define `rpl_ino_t` as either a wider integer or a structure, undefine the native `ino_t`, and redirect it to the replacement type.

```mermaid
flowchart LR
    TypeRequest["Request ino_t"] --> NativeType["Use native ino_t"]
    TypeRequest --> ReplacementCheck{"Replacement enabled?"}
    ReplacementCheck -->|"No"| NativeType
    ReplacementCheck -->|"Yes"| RplType["Define rpl_ino_t"]
    RplType --> Redirect["Redirect ino_t to replacement type"]
```

### Include Behavior

The header handles platform header requests for `off_t`, `__off64_t`, `ssize_t`, and `time_t` specially on native Windows. For the normal path, it includes the native `sys/types.h` and then applies the configured compatibility definitions. It also includes `stddef.h` for `size_t` on applicable non-glibc Windows environments.

## Data And Control Flow

Filesystem metadata consumers generally interact with this module at compile time, not through a runtime service boundary. The important flow is header selection followed by type and declaration resolution:

```mermaid
flowchart TD
    Source["Source file requests filesystem metadata"] --> Search["Compiler searches generated include paths"]
    Search --> StatWrapper["Generated sys/stat.h"]
    StatWrapper --> NativeStat["Native stat structures and constants"]
    StatWrapper --> Predicates["Portable file-kind predicates"]
    StatWrapper --> StatDeclaration["Configured stat declaration"]
    Search --> TypesWrapper["Generated sys/types.h"]
    TypesWrapper --> NativeTypes["Native inode and size types"]
    TypesWrapper --> InodeFallback["Conditional rpl_ino_t support"]
    NativeStat --> Compile["Compile consumer"]
    Predicates --> Compile
    StatDeclaration --> Compile
    NativeTypes --> Compile
    InodeFallback --> Compile
```

At runtime, the actual metadata lookup is performed by the selected native or replacement implementation. This module does not open files, walk directories, cache metadata, or emit query rows by itself.

## Portability And Configuration Notes

### Generated Configuration Is Authoritative

The many `#if 0`, `#if 1`, and feature-variable branches are the output of Gnulib configuration. They should not be interpreted as runtime feature flags. They record which portability decisions were selected when the target-specific header was generated.

### Native Definitions Are Preserved

The wrappers prefer native definitions when they are present. Fallback macros are guarded with `#ifndef` or equivalent checks, and the native headers are included before compatibility definitions. This minimizes conflicts with the macOS SDK.

### C And C++ Compatibility

The declaration helpers provide C linkage in C++ builds and optionally expose names through `GNULIB_NAMESPACE`. The generated aliases avoid changing the source-level API while allowing Gnulib replacements to be selected underneath. Compiler warning helpers can identify direct use of APIs that are considered non-portable.

### Non-Null Contracts

Where supported, `_GL_ARG_NONNULL` annotates required pointer parameters. For example, the `stat` declaration requires a non-null path and a non-null output `struct stat` pointer. These annotations assist compilers and static analysis tools; they do not replace runtime error handling.

## Error And Edge-Case Considerations

Consumers using the declarations supplied by this module should account for the normal filesystem API failure modes:

- The path may not exist or may be inaccessible.
- Permissions, symbolic links, mounts, and file races can affect observed metadata.
- A successful lookup does not guarantee that a later operation sees the same file.
- Inode and device values are platform-defined and should not be assumed to have a universal width or persistence model.
- File-type predicates that fall back to zero indicate unsupported classification, not necessarily an invalid `struct stat` value.

The module itself only establishes declarations and compile-time compatibility. Return-code interpretation and operational error reporting belong to the caller or to the selected Gnulib implementation.

## Maintenance Guidance

1. Do not edit the generated headers directly.
2. Update the Augeas/Gnulib source or target configuration that produces the headers.
3. Regenerate all affected architecture and operating-system variants together.
4. Verify that the native header remains included through `include_next`.
5. Check both C and C++ compilation paths because the alias and linkage macros have language-specific behavior.
6. Recheck feature branches when changing inode, large-file, timestamp, or symbolic-link portability settings.

## Summary

Filesystem Metadata is a target-specific Gnulib compatibility layer for the Augeas dependency in osquery. Its central responsibilities are to expose a stable `stat` interface, provide the `timespec` dependency needed by filesystem metadata APIs, and retain a configurable `rpl_ino_t` path for platforms that need inode-type adaptation. The macOS `x86_64` generated configuration primarily preserves native types and behavior while adding guarded declarations, predicates, constants, and replacement hooks needed for portable compilation.
