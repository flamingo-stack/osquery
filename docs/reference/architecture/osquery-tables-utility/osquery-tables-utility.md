# Osquery Tables Utility

The Osquery Tables Utility module provides two host-inspection tables: `file`, which exposes filesystem metadata and platform-specific link information, and `time`, which exposes a normalized view of the current system clock. Both tables are implemented in C++ under `osquery/tables/utility` and are registered through the osquery table-generation conventions.

The module is intentionally thin: query planning and constraint handling are delegated to osquery core table types, filesystem operations are delegated to the filesystem utilities, and platform-specific details are isolated behind compile-time branches.

## Module Scope

The module contains two independent table generators. Detailed implementation notes are available in the generated child documents:

- [File Table](osquery-tables-utility/file_table/file_table.md) inspects explicitly selected paths and directory contents. It reports ownership, timestamps, size, type, links, and platform-specific metadata.
- [Time Table](osquery-tables-utility/time_table/time_table.md) emits one row containing UTC calendar fields, local timezone information, Unix time, formatted timestamps, and a Windows file-time value when requested.

The source component `osquery.osquery.tables.utility.file::LnkData` is a Windows-only internal data carrier for parsed Shell Link metadata. The source component `osquery.osquery.tables.utility.time::tm` represents the C time structure used while formatting the time row.

## Architecture Overview

```mermaid
flowchart TD
    Query["SQL Query"] --> Planner["osquery QueryContext"]
    Planner --> FileTable["file table generator"]
    Planner --> TimeTable["time table generator"]
    FileTable --> Constraints["path and directory constraints"]
    Constraints --> Filesystem["Filesystem and platform APIs"]
    Filesystem --> FileRows["Filesystem metadata rows"]
    TimeTable --> Clock["System clock and timezone APIs"]
    Clock --> TimeRow["Normalized time row"]
    FileRows --> Results["Query results"]
    TimeRow --> Results
```

## Component Responsibilities

| Component | Responsibility | Platform behavior |
| --- | --- | --- |
| `file.cpp` | Resolves path and directory constraints, enumerates files, and produces metadata rows. | POSIX uses `lstat`, `stat`, Boost filesystem status, and optional BSD flags. Windows uses `platformStat` and Windows file APIs. |
| `LnkData` | Holds parsed Windows shortcut target, type, location, working directory, display mode, and comment fields. | Windows only. |
| `time.cpp` | Reads the current Unix time, converts it to UTC and local representations, and returns one row. | Shared implementation with Windows-specific timezone and timestamp handling. |
| `QueryContext` integration | Uses equality and pattern constraints and avoids unnecessary shortcut parsing when shortcut columns are not selected. | Shared osquery core behavior. |

## Data Flow

### File Queries

The `file` table first reads `path` and `directory` constraints from `QueryContext`. Equality constraints are collected directly. `LIKE` constraints are expanded through `resolveFilePattern`; path patterns use `GLOB_ALL`, while directory patterns use `GLOB_FOLDERS`. Resolved values are deduplicated in sets before enumeration.

For each explicit path, the implementation creates a row containing the path, filename, parent directory, and platform metadata. For each readable directory, it iterates immediate children and generates one row per child. Directory traversal errors are ignored for that directory so a single inaccessible entry does not abort the complete query.

On POSIX, link state is checked first with `lstat`. A symbolic link is marked with `symlink = 1`, and its target is recorded separately; metadata is then read from the target with `stat` when possible. On Windows, `platformStat` supplies the normalized metadata and optional `.lnk` parsing adds shortcut columns.

### Time Queries

The `time` table reads the current Unix timestamp, converts it to UTC using `gmtime_r`, and formats the UTC value as an osquery timestamp, weekday, and ISO 8601 string. A separate local-time conversion supplies the local timezone name. The result is returned as exactly one row.

```mermaid
flowchart LR
    FileConstraint["path or directory constraint"] --> Expand["Expand equality and LIKE patterns"]
    Expand --> Enumerate["Read selected paths or directory children"]
    Enumerate --> Inspect["Inspect platform metadata"]
    Inspect --> FileResult["Return file rows"]
    ClockInput["Current Unix time"] --> Utc["UTC conversion"]
    ClockInput --> Local["Local timezone conversion"]
    Utc --> TimeResult["Return one time row"]
    Local --> TimeResult
```

## Cross-Platform Design

The source uses compile-time platform branches rather than exposing platform conditionals to callers.

- POSIX builds include `sys/stat.h` and use POSIX metadata structures. Linux reports birth time as `0` and also initializes `pid_with_namespace` to `0`; macOS reports `st_birthtimespec` and may add a human-readable BSD flags value.
- Windows builds use Shell Link COM interfaces for shortcut inspection, Windows file metadata through `WINDOWS_STAT`, and Windows timezone APIs. Shortcut parsing validates both the `.lnk` extension and the Shell Link header size before reading target information.
- The time table keeps its main output in UTC while reporting the host's local timezone separately. Windows additionally supports the `win_timestamp` column, populated only when the query selects it.

## Operational Considerations

- Queries should constrain `path` or `directory` when possible. Directory enumeration is non-recursive and can produce many rows.
- File rows are best-effort. Missing, unreadable, malformed, or inaccessible paths are skipped rather than converted into error rows.
- Windows shortcut parsing is demand-driven. The implementation calls `context.isAnyColumnUsed` so the additional COM and file-header work is avoided unless a shortcut column is selected.
- The time table's UTC fields are stable for a single invocation, while `local_timezone` reflects the host configuration. If timezone extraction fails or is empty, it falls back to `UTC`.

## Dependencies and Integration

The module relies on osquery core table abstractions such as `QueryContext`, `QueryData`, `Row`, constraint expansion, namespace execution, and SQL value conversion helpers. It also uses osquery filesystem and system-time utilities, Boost filesystem paths, platform APIs, and logging facilities.

No published upstream or downstream artifact relationship is recorded for this repository in the available ecosystem snapshot. The snapshot has partial coverage, so the absence of recorded consumers does not prove that no external consumer exists.

## Maintenance Guide

Changes to the `file` table should preserve explicit predicate columns (`path`, `filename`, and `directory`) in every generated row because osquery may apply query constraints after generation. Platform-specific metadata should remain guarded by the appropriate compile-time branch.

Changes to the `time` table should preserve the UTC interpretation of the calendar fields and the one-row contract. New expensive or platform-specific fields should follow the existing pattern of checking column usage before collecting optional data.
