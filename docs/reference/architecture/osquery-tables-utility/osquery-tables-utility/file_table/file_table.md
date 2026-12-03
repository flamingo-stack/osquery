# File Table

The File Table implements the osquery `file` table. It resolves constrained paths and directories, inspects filesystem metadata, and returns one row per selected path or immediate directory entry. The implementation is in [`osquery/tables/utility/file.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/utility/file.cpp).

## Execution Model

`genFile` dispatches through namespace-aware execution when a namespace constraint is present, then delegates to `genFileImpl`. Compile-time platform selection routes to `genFilePosix` or `genFileWindows`.

```mermaid
flowchart TD
    Query["File query"] --> Constraints["QueryContext constraints"]
    Constraints --> Paths["Expand path constraints"]
    Constraints --> Directories["Expand directory constraints"]
    Paths --> Inspect["Inspect selected paths"]
    Directories --> Enumerate["Enumerate immediate children"]
    Enumerate --> Inspect
    Inspect --> Rows["Return QueryData rows"]
```

## Constraint Handling

`path` equality values are retained directly, while `LIKE` values are expanded with `resolveFilePattern` using `GLOB_ALL | GLOB_NO_CANON`. `directory` constraints use `GLOB_FOLDERS | GLOB_NO_CANON`. Values are stored in sets, so duplicate resolved paths are removed. Directory enumeration is non-recursive and skips unreadable or non-directory inputs.

## POSIX Behavior

`genFileInfoPosix` uses `lstat` first to detect symbolic links. Link rows set `symlink` to `1` and include `symlink_target_path`; `stat` then supplies target metadata when available. Rows include path identity, ownership, permissions, device, size, block size, hard links, access/modification/status times, and a mapped filesystem type. Linux sets `btime` and `pid_with_namespace` to `0`; Apple builds use birth time and may expose BSD flags.

## Windows Behavior

`genFileInfoWindows` obtains normalized metadata through `platformStat`, including Windows attributes, file identifiers, volume serial, and version fields. The Windows-only `LnkData` component stores Shell Link target path, target type, target location, working directory, display mode, and comment.

Shortcut parsing is projection-aware: COM and Shell Link parsing run only when a shortcut column is selected. `parseLnkData` validates the `.lnk` extension, loads the link through `IPersistFile`, checks the four-byte header-size field against `0x4C`, and extracts target and display information. Scope guards release COM interfaces.

## Failure Semantics

A failed metadata lookup drops the individual row. Invalid directories, traversal exceptions, malformed links, and inaccessible paths do not abort the whole query. This makes multi-path queries best effort while preserving rows for accessible entries.

## Core Component

`osquery.osquery.tables.utility.file::LnkData` is the Windows-only internal record used while translating Shell Link data into table columns. The broader generator keeps explicit `path`, `filename`, and `directory` values in every row so osquery predicate processing remains correct.
