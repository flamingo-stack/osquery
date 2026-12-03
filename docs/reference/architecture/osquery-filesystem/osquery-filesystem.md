# Osquery Filesystem

The Osquery Filesystem module provides the platform-neutral filesystem API used by osquery. It combines portable file opening, reading, writing, metadata, permissions, path matching, directory traversal, and socket checks with operating-system-specific implementations for POSIX systems and Windows.

The module also contains Linux-specific readers for mounted filesystems and the `/proc` pseudo-filesystem. These readers support process, descriptor, namespace, socket, and resident-memory inspection used by higher-level tables and event components.

The implementation is distributed across the following verified source files:

- [`fileops.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/filesystem/fileops.h) defines the portable file abstraction and shared filesystem operations.
- [`filesystem.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/filesystem/filesystem.cpp) implements common path, file-content, glob, directory, safety, and home-directory behavior.
- [`posix/fileops.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/filesystem/posix/fileops.cpp) maps the abstraction to POSIX file descriptors and system calls.
- [`windows/fileops.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/filesystem/windows/fileops.cpp) maps the abstraction to Windows handles, ACLs, asynchronous I/O, and version resources.
- [`linux/mounts.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/filesystem/linux/mounts.h) and [`linux/mounts.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/filesystem/linux/mounts.cpp) model mounted filesystems and collect Linux `statfs` data.
- [`linux/proc.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/filesystem/linux/proc.h) and [`linux/proc.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/filesystem/linux/proc.cpp) parse Linux process, namespace, descriptor, socket, and memory data.

## Purpose and Scope

The module is an infrastructure layer rather than a SQL table itself. It gives callers a consistent set of operations while preserving platform semantics where they matter. The central design goals are:

- Keep callers independent of POSIX descriptors versus Windows handles.
- Use `Status` and optional values to distinguish success, ordinary failure, and unavailable platform data.
- Bound file reads to protect the process from unexpectedly large inputs.
- Avoid unsafe recursive glob behavior, including directory-symlink loops.
- Apply platform-appropriate ownership, permission, and access checks.
- Expose Linux pseudo-filesystem information without making callers parse kernel files directly.

The ecosystem snapshot records no upstream or downstream package relationships for this module. Its practical consumers are osquery core, table, event, extension, configuration, and utility code within the repository.

## Architecture Overview

```mermaid
flowchart LR
    Callers["Core, tables, events, and utilities"] --> Common["Common filesystem API"]
    Common --> FileObject["PlatformFile"]
    Common --> Paths["Path, glob, and directory operations"]
    Common --> Safety["Access, ownership, and safety checks"]
    FileObject --> Posix["POSIX implementation"]
    FileObject --> Windows["Windows implementation"]
    Posix --> KernelPosix["POSIX system calls"]
    Windows --> KernelWindows["Windows handles and ACLs"]
    Common --> LinuxMounts["Linux mount inspection"]
    Common --> LinuxProc["Linux /proc inspection"]
    LinuxMounts --> ProcMounts["/proc/mounts and statfs"]
    LinuxProc --> ProcFiles["/proc/<pid> and /proc/net"]
```

## Core Components

### Platform File Abstraction

`PlatformFile` in `fileops.h` is the primary cross-platform file object. It owns a native handle, records the path, and exposes:

- `read`, `write`, `seek`, and `size` operations.
- `isValid` and `nativeHandle` for handle state and interoperation with native APIs.
- `isSpecialFile` for distinguishing ordinary disk files from streams and device-like objects.
- `getFileTimes` for access and modification timestamps.
- `isOwnerRoot`, `isOwnerCurrentUser`, `isExecutable`, and `hasSafePermissions` for security checks.
- `hasPendingIo` for non-blocking operations that have not completed.

The mode flags provide a common vocabulary for read, write, create, truncate, append, and non-blocking behavior. `SeekMode` translates begin, current, and end positions into the platform's native seek constants.

`PlatformTime` stores the two time values returned by the abstraction. `AsyncEvent` is Windows-only state used to emulate non-blocking POSIX-like behavior with overlapped I/O. `WINDOWS_STAT` is the Windows metadata record used by `platformStat`; it includes file identity, ownership identifiers, type, attributes, timestamps, hard-link count, volume information, and executable version metadata.

### Common File and Path Operations

`filesystem.cpp` builds higher-level behavior on top of `PlatformFile` and Boost.Filesystem:

- `readFile` reads either into a string or through a callback. Reads are chunked, support special files, and enforce `FLAGS_read_max`, whose default is 50 MiB. The callback form avoids requiring the entire file in memory.
- `writeTextFile` opens a target with requested permissions, applies `platformChmod`, writes the complete content, and returns a failure if creation, permission change, or writing fails.
- `pathExists`, `isDirectory`, `isReadable`, and `isWritable` provide status-based checks. Readability and writability can use either effective open attempts or access checks.
- `movePath`, `removePath`, and `createDirectory` wrap rename, recursive removal, and directory creation while preserving filesystem error messages.
- `listFilesInDirectory` and `listDirectoriesInDirectory` support non-recursive and recursive enumeration. Recursive directory traversal skips permission-denied entries and validates directory symlinks before returning them.
- `resolveFilePattern` and `listFilesInDirectory` support wildcard matching, SQL-style `%` conversion, tilde expansion, canonicalization, file-versus-directory filtering, and bounded recursive `**` expansion.
- `getHomeDirectory`, `getHomeDirectories`, and `osqueryHomeDirectory` locate user-specific storage, preferring a writable home directory and falling back to a temporary osquery directory.
- `socketExists`, `platformFopen`, `platformFileno`, `platformIsatty`, `platformIsFile`, `platformLstat`, and `getSystemRoot` provide small portability adapters used by extensions, logging, and table code.

### Safety and Permission Policy

The `safePermissions` helper is used when deciding whether a file-like object is safe to load. It rejects inaccessible paths, temporary-directory paths, directories, and files not owned by root or the current user. Unless `allow_unsafe` is enabled, executable inputs must satisfy executable and platform-specific write-safety checks. The `openframe_mode` flag provides a documented compatibility exception for one of those checks.

`platformSetSafeDbPerms` protects the database backing osquery. POSIX uses owner-only permissions equivalent to `0700`; Windows grants full access to SYSTEM and Administrators while preserving the ability to inspect the DACL. `platformChmod` maps the POSIX owner, group, and other model to native permissions. On Windows this requires constructing and ordering ACL entries, so behavior is an approximation rather than a literal mode-bit operation.

## Platform Implementations

### POSIX

The POSIX implementation uses `open`, `close`, `read`, `write`, `lseek`, `fstat`, `lstat`, `chmod`, `access`, `glob`, `fopen`, and `fileno`. Non-blocking reads track `EAGAIN` and short reads through `has_pending_io_`, which lets callers continue reading special files such as proc and sysfs nodes.

Ownership checks compare file ownership with UID 0 or the current UID. Safe permissions reject world-writable files, while user write access is intentionally tolerated by the current policy. POSIX globbing delegates to the system `glob` implementation with tilde, mark, and brace support.

### Windows

The Windows implementation uses `CreateFileW`, Windows file-search APIs, overlapped I/O, security descriptors, ACLs, named pipes, and file-version resources. It also provides compatibility definitions for access and mode constants that are not native to Windows.

`WindowsFindFiles` enumerates matching paths and can filter the results to directories. `platformGlob` walks path components, translates wildcard and brace expressions to regular expressions, expands `USERPROFILE` for `~/`, and appends directory separators to directory matches. `AsyncEvent` and the overlapped read path preserve pending-I/O semantics for non-blocking handles; writes that do not complete immediately are canceled rather than left outstanding.

`platformStat` produces `WINDOWS_STAT` data. It derives file identity from volume and file-index values, maps Windows file types and attributes, converts Windows timestamps to Unix time, reports hard links and size, and attempts to read product, file, and original-filename version information. Windows permissions are represented through ACLs, while the metadata mode field is reported as unavailable.

## Linux Mount Inspection

`MountInformation` represents one mounted filesystem with its type, device, canonicalized device alias, mount path, and mount flags. Its optional `StatFsInfo` contains block size, total and free blocks, unprivileged free blocks, total inodes, and free inodes.

`getMountedFilesystems` reads `/proc/mounts` with `setmntent` and `getmntent_r`. A custom `MountDataDeleter` guarantees `endmntent` is called when the file wrapper is destroyed. For each entry, the implementation canonicalizes the device path and calls `statfs` for capacity data. `autofs` mounts are retained as mount records but intentionally do not receive `statfs` data because querying them may trigger unwanted automount behavior.

```mermaid
flowchart TD
    Start["Request mounted filesystems"] --> Open["Open /proc/mounts"]
    Open --> Parse["Parse mount entries"]
    Parse --> Auto["Is the mount autofs?"]
    Auto -->|"Yes"| Record["Record mount without statfs"]
    Auto -->|"No"| Stat["Call statfs on mount path"]
    Stat --> Record
    Record --> Result["Return MountedFilesystems"]
```

## Linux `/proc` Inspection

The Linux proc API centralizes parsing of kernel-generated process and socket files:

- `SocketInfo` stores socket inode, network namespace, family, protocol, local and remote addresses and ports, Unix socket path, and state.
- `SocketProcessInfo` maps a socket inode to the owning process ID and file descriptor.
- `ProcessNamespaceList` maps namespace names such as `mnt`, `net`, `pid`, and `user` to namespace inode values.
- `procEnumerateProcesses` enumerates numeric directories below `/proc` and invokes a caller callback. It tolerates individual permission failures and reports failure only when no process was successfully visited.
- `procEnumerateProcessDescriptors` walks `/proc/<pid>/fd`, resolves descriptor symlinks, and invokes a callback. It explicitly tolerates descriptors disappearing during enumeration, which is expected for live processes.
- `procGetSocketList` reads protocol-specific files below `/proc/<pid>/net`. It supports IPv4, IPv6, Unix, and packet sockets, validates headers, decodes hexadecimal addresses and ports, and maps TCP state numbers to readable names.
- `procGetSocketInodeToProcessInfoMap` filters descriptor links for `socket:[inode]` targets and builds the inode ownership map.
- `getProcRSS` reads `/proc/<pid>/statm`, validates its seven-field format, converts resident pages to bytes using the configured page size, and reports conversion failures through `Expected`.

Address decoding is deliberately isolated in `procDecodeAddressFromHex` and `procDecodeUnsignedShortFromHex`. This keeps the parsing code explicit about address family and avoids exposing `/proc/net` encoding details to callers.

```mermaid
sequenceDiagram
    participant Caller
    participant Proc as "Linux proc API"
    participant Kernel as "/proc"
    Caller->>Proc: Request sockets for pid and family
    Proc->>Kernel: Read /proc/pid/net/protocol
    Kernel-->>Proc: Encoded socket rows
    Proc->>Proc: Validate, split, and decode rows
    Proc-->>Caller: SocketInfoList or Status
    Caller->>Proc: Map socket inodes to descriptors
    Proc->>Kernel: Enumerate /proc/pid/fd
    Kernel-->>Proc: Descriptor symlink targets
    Proc-->>Caller: SocketInodeToProcessInfoMap
```

## Error Handling and Operational Considerations

Most operations return `Status`. A successful status is distinct from an ordinary negative result such as “not writable,” and negative status codes are used in several APIs to indicate an underlying operation error. Callers should inspect both `ok()` and the message or code when deciding whether to continue.

Important behavior to account for:

- File reads can fail before opening, when the initial size exceeds `read_max`, during a later growth beyond the limit, or after a read error.
- Special files may report size zero even though they produce data. The read loops therefore continue while pending I/O indicates more data may arrive.
- Directory and `/proc` enumeration is inherently racy. Files, descriptors, and processes can disappear between listing and inspection.
- Recursive traversal protects against directory-symlink loops, but callers should still constrain glob patterns because recursive expansion is capped at 64 iterations.
- Linux proc visibility depends on host hardening and process permissions. Partial visibility is normal and should not be interpreted as an empty system.
- Windows named-pipe existence uses a bounded wait when removal is not requested, while POSIX socket checks validate path and directory writability.
- Windows metadata and access semantics cannot be represented perfectly with POSIX mode bits; callers should use the provided access and ACL-aware APIs rather than interpreting `WINDOWS_STAT::mode` as a native permission mask.

## Component Reference

| Component | Responsibility |
| --- | --- |
| `PlatformFile` | Owns a native file handle and provides portable I/O, seeking, size, timestamps, and security checks. |
| `PlatformTime` | Stores platform-independent access and modification time values. |
| `AsyncEvent` | Tracks Windows overlapped I/O state for non-blocking operations. |
| `WINDOWS_STAT` | Carries Windows file identity, type, ACL-derived ownership, timestamps, attributes, and version metadata. |
| `MountInformation` | Describes one Linux mount and its optional capacity statistics. |
| `StatFsInfo` | Stores Linux block and inode capacity counters. |
| `SocketInfo` | Describes a parsed Linux socket endpoint and state. |
| `SocketProcessInfo` | Associates a socket inode with a process and descriptor. |
| `stat` | The platform-native metadata structure used by POSIX and filesystem code. |
| `in_addr`, `in6_addr` | Native IPv4 and IPv6 address structures used while decoding proc socket records. |
| `LANGANDCODEPAGE` | Identifies Windows version-resource language and code-page combinations. |
| `WindowsFindFiles` | Enumerates Windows wildcard matches and directory matches. |
| `_stat64` | Windows descriptor metadata structure used by `platformIsFile`. |

## Maintenance Guidance

Changes to common APIs should be evaluated against both POSIX and Windows implementations. In particular, mode flags, pending-I/O behavior, path separators, glob expansion, permission checks, and timestamp conversion must retain equivalent caller-visible behavior.

Changes to Linux parsers should preserve tolerant handling of partial `/proc` visibility and malformed or concurrently changing records. Changes to mount parsing should retain RAII cleanup for `mntent` handles and should not introduce automatic traversal of `autofs` mounts.

The module does not define a public package version or recorded external consumers in the current ecosystem snapshot. Its compatibility surface is therefore primarily the internal osquery headers and the behavior relied upon by the repository's tables, event publishers, extensions, and utilities.
