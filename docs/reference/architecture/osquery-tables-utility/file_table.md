# File Table

The File Table module implements the osquery `file` table. It collects metadata for explicitly constrained paths and for entries inside explicitly constrained directories. The implementation has separate POSIX and Windows execution paths, while sharing constraint expansion and query dispatch logic.

Source: [File Table implementation](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/utility/file.cpp)

## Purpose and Scope

The File Table provides queryable file-system metadata without recursively walking arbitrary locations. A query can identify individual paths through the `path` column or enumerate the immediate contents of directories through the `directory` column. Both equality and `LIKE` constraints are expanded into concrete paths before metadata collection begins.

The module also:

- Preserves explicit `path`, `filename`, and `directory` values so query predicates match the values supplied by the caller.
- Reports POSIX file identity, ownership, permissions, timestamps, type, link state, and platform-specific metadata.
- Reports Windows file identity, ownership, timestamps, attributes, version information, and volume data.
- Resolves POSIX symbolic links and records their targets.
- Optionally parses Windows Shell Link files when shortcut columns are requested.
- Executes inside an operating-system namespace when a namespace constraint is present.

## Architecture Overview

```mermaid
flowchart TD
    Query["osquery file query"] --> GenFile["genFile"]
    GenFile --> Namespace{"Namespace constraint?"}
    Namespace -->|"Yes"| NamespaceExec["generateInNamespace"]
    Namespace -->|"No"| DirectExec["genFileImpl"]
    NamespaceExec --> GenImpl["genFileImpl"]
    DirectExec --> GenImpl
    GenImpl --> Platform{{"Operating system?"}}
    Platform -->|"Windows"| Windows["genFileWindows"]
    Platform -->|"POSIX"| Posix["genFilePosix"]
    Windows --> Results["QueryData rows"]
    Posix --> Results
```

`genFile` is the public table-generation entry point. It selects namespace-aware execution when required and otherwise creates a `GLOGLogger` before delegating to `genFileImpl`. The compile-time `WIN32` condition selects the Windows or POSIX implementation.

## Component Responsibilities

### Query Dispatch

`genFile` and `genFileImpl` establish the execution boundary. `genFile` handles namespace routing, while `genFileImpl` chooses the platform-specific generator.

### Constraint Expansion

`getPathsFromConstraints` reads `path` constraints and expands `LIKE` patterns with `GLOB_ALL | GLOB_NO_CANON`. `getDirsFromConstraints` performs the equivalent operation for `directory` constraints, using `GLOB_FOLDERS | GLOB_NO_CANON`. Equality values are retained directly, and unresolved patterns do not add results.

The `NO_CANON` behavior preserves the query's path representation rather than forcing canonical path conversion. This is important because the row generator separately populates path-related columns for predicate matching.

### Platform Row Generation

`genFileInfoPosix` and `genFileInfoWindows` build one `Row` for each resolved path or directory entry. Both functions populate the common identity columns before adding platform-specific fields.

### Windows Shortcut Parsing

The Windows-only `LnkData` structure stores shortcut-specific values:

- `target_path`
- `target_type`
- `target_location`
- `start_in`
- `run`
- `comment`

`parseLnkData` validates the `.lnk` extension, loads the Shell Link through COM, verifies the Shell Link header size, and reads target and display information through Windows Shell APIs. Scope guards release COM interfaces on every exit path.

## Query and Data Flow

```mermaid
flowchart LR
    Constraints["Query constraints"] --> PathExpand["Expand path equality and LIKE"]
    Constraints --> DirExpand["Expand directory equality and LIKE"]
    PathExpand --> PathRows["Generate row for each resolved path"]
    DirExpand --> Readable{{"Readable directory?"}}
    Readable -->|"No"| Skip["Skip directory"]
    Readable -->|"Yes"| Iterate["Iterate immediate entries"]
    Iterate --> EntryRows["Generate row for each entry"]
    PathRows --> Output["QueryData"]
    EntryRows --> Output
```

The two constraint families are processed independently. A query may provide either family or both. Directory enumeration is non-recursive: each directory entry is inspected, but nested directories are not traversed automatically.

## POSIX Execution

`genFilePosix` first expands constrained paths and calls `genFileInfoPosix` for each one. It then expands constrained directories, skips unreadable or non-directory values, and iterates each readable directory with `boost::filesystem::directory_iterator`.

`genFileInfoPosix` uses a two-stage stat strategy:

1. `lstat` determines whether the requested path itself is a symbolic link and, when applicable, records `symlink_target_path`.
2. `stat` follows the link to obtain target metadata. If following the link fails, the link metadata remains the fallback.

The generated POSIX fields include:

| Column | Meaning |
| --- | --- |
| `path` | Requested or enumerated path |
| `filename` | Final path component |
| `directory` | Parent directory supplied to row generation |
| `symlink` | `1` when `lstat` identifies a symbolic link, otherwise `0` |
| `symlink_target_path` | Symbolic-link target when the entry is a link |
| `inode` | Inode number |
| `uid` | Owner user ID |
| `gid` | Owner group ID |
| `mode` | Permission string produced by `lsperms` |
| `device` | Device identifier |
| `size` | File size in bytes |
| `block_size` | Preferred filesystem block size |
| `hard_links` | Hard-link count |
| `atime` | Last access time |
| `mtime` | Last modification time |
| `ctime` | Metadata-change time |
| `btime` | Birth time where the platform exposes it |
| `type` | File type such as `regular`, `directory`, or `symlink` |
| `bsd_flags` | BSD file flags on Apple platforms |
| `pid_with_namespace` | Linux-only namespace-related field, initialized to `0` |

Linux does not expose a birth time through the structure used here, so `btime` is set to `0` on Linux. Apple builds use `st_birthtimespec.tv_sec`. File types are mapped from Boost filesystem types through `kTypeNames`; unknown values become `unknown`.

```mermaid
sequenceDiagram
    participant Q as Query
    participant G as genFilePosix
    participant F as genFileInfoPosix
    participant FS as POSIX filesystem
    Q->>G: Provide path and directory constraints
    G->>G: Expand equality and LIKE constraints
    G->>F: Inspect each resolved path
    F->>FS: lstat requested path
    FS-->>F: Link state and link metadata
    F->>FS: stat path or use link metadata
    FS-->>F: File metadata
    F-->>G: Append row
    G->>FS: Enumerate readable directories
    FS-->>G: Immediate directory entries
    G->>F: Inspect each entry
    F-->>G: Append row
    G-->>Q: Return QueryData
```

## Windows Execution

`genFileWindows` follows the same two-source input model as the POSIX path: constrained paths are inspected directly, and readable constrained directories are enumerated one level deep. Directory entries are passed to `genFileInfoWindows` with shortcut inspection disabled because directory enumeration does not need to parse every possible shortcut unless the implementation is called for a specific path with shortcut columns selected.

`genFileInfoWindows` obtains metadata through `platformStat` and emits the common path columns plus Windows-specific values:

| Column group | Values |
| --- | --- |
| Identity | `inode`, `file_id`, `volume_serial`, `device` |
| Ownership and permissions | `uid`, `gid`, `mode`, `attributes` |
| Size and links | `size`, `block_size`, `hard_links` |
| Times | `atime`, `mtime`, `ctime`, `btime` |
| File classification | `type`, `symlink` |
| Version metadata | `product_version`, `file_version`, `original_filename` |
| Shortcut metadata | `shortcut_target_path`, `shortcut_target_type`, `shortcut_target_location`, `shortcut_start_in`, `shortcut_run`, `shortcut_comment` |

Before attempting shortcut parsing, the generator checks whether any shortcut column is used by the query. This projection-aware behavior avoids COM and Shell Link work when those columns are not requested.

```mermaid
flowchart TD
    WindowsQuery["Windows file query"] --> ResolvePaths["Resolve path constraints"]
    ResolvePaths --> WindowsPathRow["genFileInfoWindows"]
    WindowsQuery --> ResolveDirs["Resolve directory constraints"]
    ResolveDirs --> DirectoryCheck{"Readable directory?"}
    DirectoryCheck -->|"No"| WindowsSkip["Skip"]
    DirectoryCheck -->|"Yes"| WindowsIterate["Enumerate immediate entries"]
    WindowsIterate --> WindowsEntryRow["genFileInfoWindows"]
    WindowsPathRow --> ShortcutCheck{"Shortcut columns used?"}
    ShortcutCheck -->|"Yes"| ParseShortcut["parseLnkData"]
    ShortcutCheck -->|"No"| WindowsOutput["Append row"]
    ParseShortcut --> WindowsOutput
    WindowsEntryRow --> WindowsOutput
```

### Shell Link Validation and Extraction

`parseLnkData` rejects a candidate when any of the following checks fail:

1. The path does not use the `.lnk` extension.
2. The Shell Link COM object cannot be created.
3. The `IPersistFile` interface cannot be acquired.
4. The link cannot be loaded for reading.
5. The file is shorter than the four-byte header-size field.
6. The header-size field is not `0x4C`.
7. Windows cannot obtain the target path, target type, working directory, description, or display mode.

The display mode is converted by `showCmdToString` into `Normal window`, `Maximized`, `Minimized`, or `Unknown`. The target type is obtained with `SHGetFileInfoW`, and Windows wide strings are converted through the repository's Windows string conversion utility.

## Error Handling and Safety

The module generally treats filesystem failures as a reason to omit a row rather than fail the complete query:

- Failed `lstat` calls discard the individual POSIX path.
- Failed Windows `platformStat` calls discard the individual Windows path.
- Unreadable or invalid directory constraints are skipped.
- Filesystem exceptions during directory iteration are caught and ignored.
- Invalid or unsupported Windows shortcuts return no shortcut data.
- Windows COM interfaces are released through scope guards.

This behavior allows a query over multiple paths to return metadata for accessible entries even when another entry disappears, is inaccessible, or cannot be parsed during execution.

## Dependencies and Integration Points

The implementation relies on the following osquery subsystems:

- The table and query model supplies `QueryContext`, constraint sets, `QueryData`, `Row`, and column-projection checks.
- Filesystem utilities provide path expansion, readability checks, directory checks, and filesystem operations.
- File operations and system utilities provide platform metadata and permission formatting.
- Namespace support executes the `file` table generator in the requested namespace.
- Logging provides `GLOGLogger`, `TLOG`, and verbose diagnostic output.
- Scope guards manage Windows COM lifetime.
- Windows string conversion translates Shell API wide-character values into osquery strings.

The module is part of the utility table area and is consumed through the osquery table-query framework rather than exposing a standalone service API.

## Operational Characteristics

- Path constraints inspect only the resolved paths supplied by the query.
- Directory constraints enumerate only immediate children.
- `LIKE` constraints are expanded as filesystem patterns before row generation.
- Results can contain both direct-path rows and directory-entry rows when both constraint types are supplied.
- Metadata may reflect the target of a POSIX symbolic link, while link state and target path are retained separately.
- Windows shortcut parsing is conditional on requested output columns and is limited to valid Shell Link files.
- Platform differences are compile-time controlled with `WIN32`, Linux, and Apple conditionals.

## Limitations

The implementation does not recursively traverse directories, calculate file hashes, or read file contents. It also does not synthesize missing platform metadata: fields such as Linux birth time are explicitly set to zero when the operating system interface does not provide them. Access permissions and filesystem races can cause individual rows to be absent or to represent a state that changed immediately after discovery.
