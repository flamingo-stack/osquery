# Filesystem Metadata

The Filesystem Metadata module is the generated GNUlib compatibility layer for filesystem status types and interfaces on Linux x86_64. It wraps the platform `sys/stat.h` header, fills in missing POSIX and GNUlib definitions when required, and exposes the declarations needed by code that inspects file type, permissions, links, ownership, size, and timestamps.

This module is part of the Linux x86_64 GNUlib variant assembled by the Augeas build. It is a header-level portability component rather than an osquery table or runtime service: it does not walk directories, read filesystem records, or emit query rows by itself.

## Scope and Responsibilities

The module has two documented core components:

- `stat`: the `stat` function declaration, including its path and output-buffer contract.
- `timespec`: the `struct timespec` type used by nanosecond-resolution filesystem timestamps, including the `st_ctim` member represented in the generated header.

The generated header also supplies the surrounding compatibility surface:

- Imports the native `sys/types.h`, `time.h`, and `sys/stat.h` definitions.
- Provides a split include guard so `include_next` works correctly.
- Normalizes file-kind predicates such as `S_ISDIR`, `S_ISREG`, `S_ISLNK`, and `S_ISSOCK`.
- Supplies permission and special-bit constants such as `S_IRUSR`, `S_IWUSR`, `S_IXUSR`, `S_ISUID`, `S_ISGID`, and `S_ISVTX` when the platform does not define them.
- Exposes timestamp update constants `UTIME_NOW` and `UTIME_OMIT` when absent.
- Declares or aliases filesystem operations according to GNUlib configuration, including `stat`, `lstat`, `fstat`, `mkdir`, and related `*at` or timestamp functions.
- Provides C and C++ compatibility macros for system declarations, replacement declarations, aliases, and compiler warnings.

## Position in the Build

The header is generated under the Linux x86_64 Augeas GNUlib tree. Its dependencies are primarily platform headers and GNUlib configuration macros. The generated file is consumed during compilation by code that needs a portable `struct stat` and filesystem operation declarations.

```mermaid
flowchart TD
    Build["Augeas Linux x86_64 build"] --> Generated["Generated GNUlib sys/stat.h"]
    Types["sys/types.h"] --> Generated
    Time["time.h and struct timespec"] --> Generated
    Native["Native sys/stat.h"] --> Generated
    Generated --> StatApi["stat and related declarations"]
    Generated --> Metadata["File type, mode, size, and timestamp metadata"]
```

The module sits beside other generated GNUlib compatibility areas in the same Linux x86_64 variant. The standard-library and platform-type definitions provide related scalar types, while the time and clock definitions provide the timestamp types that appear in filesystem status structures. Those sibling areas are build inputs and compatibility context; this module remains responsible for the `sys/stat.h` contract.

## Header Inclusion Model

The header supports two inclusion modes:

1. A special system-header mode, selected with `__need_system_sys_stat_h`, forwards directly to the next platform `sys/stat.h` header.
2. Normal inclusion first imports the platform declarations and then adds GNUlib definitions behind `_GL_SYS_STAT_H`.

The `include_next` mechanism is important because the generated header must augment the system header without recursively including itself. The split guard ensures that the native declarations are seen before the compatibility layer's additions are evaluated.

```mermaid
flowchart TD
    Include["Source includes sys/stat.h"] --> Mode{"Special system-header mode?"}
    Mode -->|"Yes"| NativeOnly["Include next native sys/stat.h"]
    Mode -->|"No"| Types["Include sys/types.h"]
    Types --> Clock["Include time.h"]
    Clock --> Native["Include next native sys/stat.h"]
    Native --> Guard["Enter GNUlib compatibility guard"]
    Guard --> Definitions["Add missing types, macros, and declarations"]
    NativeOnly --> Done["Header available"]
    Definitions --> Done
```

## Core Components

### `stat`

The `stat` component declares the path-based filesystem status operation:

```c
int stat(const char *name, struct stat *buf);
```

The first argument identifies the filesystem object. The second argument points to the caller-owned `struct stat` output buffer. The generated declaration marks both pointer arguments as non-null when GNU compiler attributes are available through `_GL_ARG_NONNULL`.

The header deliberately keeps the declaration compatible with the system implementation. In configurations where a replacement implementation is selected, GNUlib can redirect the operation to an `rpl_`-prefixed function. In the supplied Linux x86_64 configuration, the active declaration path aliases the system `stat` symbol while retaining GNUlib's C++ alias and portability-warning machinery.

The surrounding status API includes:

- `lstat`, for obtaining status without following a symbolic link where supported.
- `fstat`, for obtaining status from an open file descriptor.
- `fstatat`, for descriptor-relative status operations when enabled.
- `mkdir` and related directory or special-file operations.
- `futimens` and `utimensat`, for timestamp updates when enabled.

These declarations are conditionally controlled by generated feature flags. Many replacement branches are disabled in the captured Linux x86_64 output, but they remain in the generated template to support other platforms and configure combinations.

### `timespec`

The `timespec` component represents a timestamp with separate seconds and fractional-second fields. The generated `struct stat` contract uses timestamp members such as `st_atim`, `st_mtim`, and `st_ctim` when the platform exposes nanosecond-resolution fields. The documented component specifically identifies the `st_ctim` member:

```c
struct timespec st_ctim;
```

`st_ctim` is the status-change timestamp on platforms using the `timespec` form of `struct stat`. It is distinct from modification time and access time. The actual availability and layout of these members remain platform-dependent, which is why the header includes `time.h` and conditionally preserves the native structure definition.

On platforms that use second-resolution fields instead, the generated compatibility logic can fall back to `st_atime`, `st_mtime`, and `st_ctime`. Consumers should use the structure and macros exposed by the target build rather than assuming one timestamp layout across operating systems.

## Metadata Surface

When a consumer calls `stat` successfully, the returned `struct stat` supplies the data used to describe a filesystem object. Depending on the native platform definition, the fields include:

| Metadata group | Typical fields or macros | Meaning |
| --- | --- | --- |
| Identity | `st_dev`, `st_ino` | Device and inode identity |
| Type and permissions | `st_mode`, `S_ISDIR`, `S_ISREG`, `S_IRUSR` | Object kind and access mode |
| Links and ownership | `st_nlink`, `st_uid`, `st_gid` | Link count and owner/group identifiers |
| Size and storage | `st_size`, optionally `st_blksize`, `st_blocks` | Logical size and platform storage details |
| Timestamps | `st_atim`, `st_mtim`, `st_ctim`, or second-resolution variants | Access, modification, and status-change times |
| Special devices | `st_rdev` and special-file predicates | Device identity for device nodes where supported |

The header does not calculate or transform these values. It makes the native structure and the portable inspection macros available to the compilation units that perform that work.

## File-Type and Permission Macros

The compatibility layer fills gaps in the platform's macro set. File-kind predicates compare the mode value against `S_IFMT` and the relevant `S_IF*` constant. Examples include:

- `S_ISBLK`: block device.
- `S_ISCHR`: character device.
- `S_ISDIR`: directory.
- `S_ISFIFO`: FIFO or named pipe.
- `S_ISLNK`: symbolic link.
- `S_ISREG`: regular file.
- `S_ISSOCK`: socket.

If a platform does not define a particular file-kind constant, the corresponding predicate safely evaluates to false. This lets portable code compile without pretending that unsupported object types exist on every operating system.

Permission macros are similarly normalized across owner, group, and other classes. The header derives group and other masks by shifting the owner masks when required, and provides aggregate masks such as `S_IRWXU`, `S_IRWXG`, `S_IRWXO`, `S_IXUGO`, and `S_IRWXUGO`.

## Declaration and Alias Strategy

The generated code contains a small declaration framework for C and C++:

```mermaid
flowchart LR
    Feature["Configured feature flags"] --> Branch{"Native symbol sufficient?"}
    Branch -->|"Yes"| System["System declaration and C++ system alias"]
    Branch -->|"No"| Replacement["rpl_ replacement declaration and alias"]
    System --> Warning["Optional portability warning"]
    Replacement --> Warning
    Warning --> Consumer["Consumer compilation unit"]
```

The strategy has several goals:

- Preserve C linkage through `_GL_EXTERN_C`.
- Allow a GNUlib replacement to be selected without changing consumer call sites.
- Provide a C++ namespace alias when `GNULIB_NAMESPACE` is configured.
- Emit warnings for direct use of symbols that GNUlib considers portability-sensitive.
- Annotate non-null arguments with `_GL_ARG_NONNULL` where supported.

The macros are copied into the generated header so it remains self-contained with respect to the declaration and warning behavior it needs.

## Platform and Configuration Behavior

Although this instance targets Linux x86_64, the generated header contains branches for systems with materially different filesystem APIs, including native Windows and platforms with incomplete or nonstandard declarations. Most such branches are disabled by generated `#if 0` or feature-test conditions in this build.

Important portability cases include:

- Native Windows may expose directory creation through `_mkdir` with a different signature. The header contains a wrapper that accepts the POSIX-style mode argument and calls `_mkdir` when that platform path is active.
- Platforms without symbolic links can map `lstat` to `stat`, because link dereferencing does not create a distinction there.
- Large-file support may require platform-specific `stat` spellings such as `_stati64`.
- Some systems lack selected file-type constants or timestamp update functions. The header supplies safe defaults, aliases, or warnings instead of unconditionally assuming POSIX completeness.
- Structure layout and timestamp precision remain native ABI concerns. The compatibility header supplements declarations but does not impose one universal binary layout over every platform.

## Processing Flow for a Consumer

A typical consumer flow is compile-time portability followed by runtime metadata access:

```mermaid
sequenceDiagram
    participant Source as Consumer source
    participant Header as Generated sys/stat.h
    participant Libc as Platform libc
    participant Object as Filesystem object
    Source->>Header: Include filesystem status declarations
    Header-->>Source: Provide stat, struct stat, and macros
    Source->>Libc: Call stat(path, buffer)
    Libc->>Object: Resolve path and read status
    Object-->>Libc: Return native status data
    Libc-->>Source: Populate struct stat
    Source->>Source: Interpret mode, size, identity, and timestamps
```

A failure from the runtime `stat` call is returned by the platform implementation; the generated header does not provide error handling or retry behavior. Consumers must apply the platform's normal errno and permission handling around the call.

## Build and Maintenance Notes

- The file begins with a generated-file notice and should not be edited manually.
- Changes should be made in the GNUlib or Augeas generation/configuration inputs, then regenerated for the affected architecture.
- Any change to `struct stat` assumptions must be reviewed against the target libc ABI and the corresponding `sys/types.h` and `time.h` definitions.
- Tests that compile with `IN_AUGEAS_GNULIB_TESTS` may exercise alias declarations differently from ordinary consumers.
- Portability warnings are intentional: they identify calls whose signatures or availability vary across supported platforms.

## Limitations

The Filesystem Metadata module does not:

- Enumerate files or directories.
- Hash file contents.
- Resolve paths beyond what the native status call does.
- Normalize timestamps into a common timezone or unit.
- Provide access-control policy, audit logging, or filesystem event monitoring.
- Guarantee that optional fields such as block counts, symbolic-link support, or nanosecond timestamps exist on every target.

Those responsibilities belong to the higher-level consumers and platform-specific libraries that use this compatibility layer.

## Summary

Filesystem Metadata provides the Linux x86_64 GNUlib bridge between native `sys/stat.h` behavior and portable consumers. Its `stat` declaration supplies the path-based status entry point, while its `timespec` support preserves high-resolution timestamp structure members such as `st_ctim`. The rest of the generated header normalizes predicates, permission constants, aliases, and feature-dependent declarations so filesystem metadata code can compile consistently across platforms without embedding platform-specific header logic in every consumer.
