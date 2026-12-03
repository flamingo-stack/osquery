# Osquery Tables System Darwin

## Purpose

The Osquery Tables System Darwin module implements macOS-specific system tables. It translates native Darwin APIs and on-disk formats into osquery `QueryData`, `Row`, and `TableRows` results. The module covers mounted filesystems, CUPS printers and jobs, installed package metadata, preferences and property lists, processes, open files and sockets, process memory maps, and kernel `sysctl` controls.

The implementation is platform-specific: it uses Core Foundation, CUPS, `libproc`, Mach task APIs, BSD sockets, `sysctl`, filesystem APIs, and the macOS Bill of Materials format. Query constraints are used where they can reduce work, especially for process and preference queries.

## Module Boundaries

This module is a collection of table generators rather than a single service. Each source file owns one family of native data:

| Source file | Responsibility | Native source |
| --- | --- | --- |
| `cups_destinations.cpp` | Enumerates configured printer destinations and destination options | CUPS |
| `cups_jobs.cpp` | Enumerates all visible print jobs | CUPS |
| `mounts.cpp` | Reports mounted filesystems and capacity metadata | `getmntinfo` and `statfs` |
| `packages.h` and its implementation | Defines structures and access helpers for Apple BOM files | Package receipt BOM format |
| `preferences.cpp` | Flattens Core Foundation preferences and plist values | Core Foundation preferences and plist parsing |
| `processes.cpp` | Reports processes, environments, memory regions, and loaded libraries | `libproc`, Mach, `sysctl`, dyld |
| `process_open_descriptors.cpp` | Reports process vnode descriptors and network sockets | `libproc` and BSD socket structures |
| `sysctl_utils.cpp` | Enumerates and decodes Darwin kernel controls | `sysctl` |

The supplied components are native data structures and RAII or traversal helpers used by the generators. Table registration and schema declarations are outside the provided source excerpts, so this document describes the observable generator behavior shown in those excerpts without assigning unverified table names to every function.

## Architecture Overview

```mermaid
flowchart LR
    Query["SQL Query"] --> Context["QueryContext constraints"]
    Context --> Generators["Darwin table generators"]
    Generators --> CUPS["CUPS APIs"]
    Generators --> Proc["libproc and sysctl"]
    Generators --> Mach["Mach task and VM APIs"]
    Generators --> CF["Core Foundation and plist APIs"]
    Generators --> FS["Filesystem and mount APIs"]
    Generators --> BOM["Apple BOM parser"]
    CUPS --> Rows["QueryData or TableRows"]
    Proc --> Rows
    Mach --> Rows
    CF --> Rows
    FS --> Rows
    BOM --> Rows
```

Every generator follows the same high-level pattern:

1. Read a constrained or system-wide native data set.
2. Validate native API results and skip unavailable records.
3. Convert native strings, numbers, timestamps, addresses, and flags into osquery row values.
4. Return rows while releasing API-owned memory or Mach resources.

## Component Families

### Printing And CUPS

`CupsDestinations` owns the array returned by `cupsGetDests` and releases it with `cupsFreeDests`. Its iterator exposes each `cups_dest_t` entry to `genCupsDestinations`. Destinations with no options still produce a row containing the destination name. Destinations with options produce one row per option, with `name`, `option_name`, and `option_value` values.

`CupsJobs` applies the same ownership pattern to the array returned by `cupsGetJobs`. It requests all jobs using `CUPS_WHICHJOBS_ALL` and releases the result with `cupsFreeJobs`. Each job row contains its title, destination, submitting user, format, byte size, completion time, processing time, and creation time.

```mermaid
flowchart TD
    Start["CUPS generator"] --> Dest["cupsGetDests or cupsGetJobs"]
    Dest --> Check{{"Native array available?"}}
    Check -->|"No records"| Empty["Return empty or no rows"]
    Check -->|"Records"| Convert["Convert each destination or job"]
    Convert --> Release["cupsFreeDests or cupsFreeJobs"]
    Release --> Result["Return QueryData"]
```

### Mounted Filesystems

`genMounts` calls `getmntinfo` with `MNT_WAIT`. If the call returns zero mounts, it returns an empty result. Otherwise, each `statfs` record becomes a row with:

- Mount path and source device.
- A canonicalized device alias.
- Filesystem type and mount flags.
- Total, free, and available block counts.
- Block size.
- Total and free inode counts.
- Owning user ID.

The generator reports native counters as integer or large-integer values and does not attempt to normalize filesystem units beyond preserving the kernel-provided block fields.

### Package BOM Structures

The package component defines packed structures for parsing Apple Bill of Materials data. `BOMHeader` identifies the BOM store and records offsets and lengths for blocks, indexes, and variables. `BOMBlockTable` and `BOMPointer` locate variable-sized regions. `BOMTree`, `BOMPaths`, and `BOMPathIndices` describe the path index tree. `BOMPathInfo1`, `BOMPathInfo2`, and `BOMFile` connect path IDs with file metadata and names. `BOMVar` and `BOMVars` represent named variables.

The `BOM` class retains a pointer and size for the input buffer and exposes three guarded lookup operations:

- `isValid()` reports whether header parsing completed successfully.
- `getPointer()` resolves a block pointer and can return its length.
- `getPaths()` resolves a path index.
- `getVariable()` walks the variable area using a caller-provided offset.

The packed declarations are intentionally close to the binary format. Consumers must therefore treat offsets, lengths, flexible array members, and endianness or bounds checks as format-sensitive. The provided header does not itself expose a package query generator; it supplies the parser model used by package-table code.

### Preferences And Property Lists

The preferences implementation supports two related data sources:

1. Core Foundation application preferences, optionally filtered by `username` and `domain`.
2. Explicit plist files selected through the `path` constraint.

`TRowResults` carries a base row, a mutable result collection, and recursion depth while dictionary values are expanded. Dictionaries extend the `subkey` using slash-separated keys. Arrays extend it using numeric indexes. Scalar values are emitted as strings, including numbers, strings, dates, and booleans. Binary `CFData` values are deliberately not emitted.

The recursion guard `kPreferenceDepthLimit` is 20. When the limit is exceeded, the implementation logs the affected domain and stops descending that branch. Forced preferences are detected through `CFPreferencesAppValueIsForced`; forced values are copied and released explicitly.

For plist paths, equality constraints are expanded through filesystem glob resolution. Unreadable, nonexistent, or unparsable files are skipped. Nested plist values are flattened into rows containing the source path, top-level key, nested `subkey`, and scalar `value`.

```mermaid
flowchart TD
    Input["Preference query"] --> Source{{"Core Foundation domain or plist path?"}}
    Source --> Domains["Enumerate user and host domains"]
    Source --> File["Resolve and parse plist"]
    Domains --> Value["Read CF value"]
    File --> Value
    Value --> Scalar{{"Scalar value?"}}
    Scalar -->|"Yes"| Emit["Emit flattened row"]
    Scalar -->|"No"| Container["Walk dictionary or array"]
    Container --> Limit{{"Depth limit exceeded?"}}
    Limit -->|"Yes"| Stop["Log and stop branch"]
    Limit -->|"No"| Value
```

### Processes

The process implementation builds a PID set with `getProcList`. An equality constraint on `pid` avoids enumerating every process; otherwise `proc_listpids` supplies the set. Negative process identifiers are ignored.

For each process, `genProcesses` conditionally gathers data based on columns used by the query:

- BSD process and credential information, including parent and process group IDs, real/effective/saved credentials, nice value, and mapped state.
- Executable name, path, and whether the executable remains on disk.
- Current working directory and process root.
- Command-line arguments from `KERN_PROCARGS2`.
- Thread count from `PROC_PIDTASKINFO`.
- Unique process and parent identifiers.
- CPU type, CPU subtype, and Rosetta translation status for ARM64 processes.
- Resource usage, including memory footprint, user and system time, and disk I/O.

The implementation uses `ProcessesRow` for the process table and avoids expensive native calls when the corresponding output columns are not requested. Process paths normally come from `proc_pidpath`; when running as root, a failed path lookup can fall back to the first executable memory region.

`genProcessEnvs` reads the same process argument area and separates environment entries from arguments. It emits one row per key and value. Access can fail because of permissions, process races, or unavailable process metadata; those cases produce missing data rather than fabricated values.

### Process Memory Maps And Libraries

`genProcessMemoryMap` obtains a task port with `task_for_pid`, recursively walks regions with `vm_region_recurse_64`, and caps traversal at `MAX_MEMORY_MAPS` (512). Each region reports its address range, permissions, path, pseudo-region status, offset, device identifier, and a placeholder inode value of zero.

The implementation also reads dyld image information from the target task. `genProcessLibraries` locates the target's `dyld_all_image_infos`, reads the image array and each image path with `vm_read_overwrite`, and maps image load addresses to library paths. These mappings allow subregions of the dyld shared cache to be represented with library-specific paths.

Memory inspection can fail for invalid processes or insufficient permissions. In those cases the generator returns whatever rows were collected, or none. Mach task ports are deallocated after traversal.

### Open Files And Sockets

`process_open_descriptors.cpp` reuses `getProcList` from the process implementation. A `pid` constraint is checked before descriptor enumeration, avoiding work for unrelated processes.

`genOpenDescriptors` obtains the descriptor list with `proc_pidinfo` and dispatches by descriptor type:

- Vnode descriptors are queried with `PROC_PIDFDVNODEPATHINFO` and emit process ID, descriptor number, and path.
- Internet sockets are queried with `PROC_PIDFDSOCKETINFO`. TCP state, local and remote addresses, and ports are decoded from Darwin socket structures. IPv4 and IPv6 are converted with `inet_ntop`.
- Unix sockets emit their path, family, protocol, and normalized empty address and port fields.
- Unsupported socket families are ignored.

TCP states are translated to stable names such as `LISTEN`, `ESTABLISHED`, `CLOSE_WAIT`, and `TIME_WAIT`. For IPv4 and IPv6 sockets, protocol values are normalized to TCP (6) or UDP (17), and family values are normalized to the conventional IPv4 (2) and IPv6 (10) numbers. Kernel socket pointers are not exposed as a meaningful socket identifier.

```mermaid
flowchart LR
    Pids["Constrained PID set"] --> Fds["proc_pidinfo descriptor list"]
    Fds --> Kind{{"Vnode or socket?"}}
    Kind -->|"Vnode"| File["proc_pidfdinfo vnode path"]
    Kind -->|"Socket"| Socket["proc_pidfdinfo socket info"]
    Socket --> Inet{{"Internet or Unix family?"}}
    Inet -->|"Internet"| Network["Decode addresses, ports, and TCP state"]
    Inet -->|"Unix"| Unix["Decode socket path"]
    File --> Rows["Emit rows"]
    Network --> Rows
    Unix --> Rows
```

### Darwin Sysctl Controls

`sysctl_utils.cpp` enumerates kernel management information bases and reports their canonical names, subsystems, types, configured values, and current values. Known subsystems include `kern`, `vm`, `vfs`, `net`, `debug`, `hw`, `machdep`, and `user`.

`genControlInfoFromName` resolves a named control with `sysctlnametomib`. `genAllControls` walks controls with the debug iteration interface and limits enumeration to `MAX_CONTROLS` (1024) to prevent an endless lookup loop. `genControlInfo` then requests the description, type, optional configured value, and current value.

Opaque structures are expanded into field rows for four recognized formats:

- `clockinfo`: `hz`, `tick`, `tickadj`, `profhz`, and `stathz`.
- `timeval`: seconds and microseconds.
- `loadavg`: three load averages normalized by `fscale`.
- `xsw_usage`: total, used, available swap values in MiB and an encryption flag.

Unknown opaque structures remain represented by their parent row rather than being guessed or decoded using an unsupported layout.

## Query Optimization And Failure Behavior

The module is designed for live-system inspection, where processes can exit and kernel objects can change during a query. Important behaviors are:

- Equality constraints on `pid` restrict process, environment, open-file, and open-socket work.
- Preference `domain`, `username`, and plist `path` constraints narrow expensive enumeration.
- Process generators inspect only columns requested by the query where possible.
- Native API failures generally result in skipped records or empty results, with selected diagnostic logging.
- CUPS arrays, Core Foundation objects, and Mach task ports have explicit cleanup paths.
- Preference recursion is bounded to avoid unbounded stack growth.
- Memory-map traversal is bounded to 512 regions.
- Sysctl enumeration is bounded to 1024 controls.

These choices favor safe, bounded collection over partial rows with invented defaults. Some fields intentionally use sentinel values such as `-1` when Darwin cannot provide a value, while unsupported socket families and unreadable objects are omitted.

## Platform And Security Considerations

The module requires macOS APIs and headers and is not portable to Linux or Windows. Several data sources are permission-sensitive:

- Process command lines and environments may be unavailable.
- `task_for_pid` and process memory reads may require elevated privileges or entitlements.
- Process paths can disappear while a query is running.
- Kernel and sysctl metadata can vary by macOS release.
- CUPS visibility depends on the local print service and its configured destinations.

Consumers should treat empty or incomplete results as potentially caused by permissions, process races, unavailable services, or OS-version differences rather than assuming that the corresponding system data does not exist.

## Data Flow Summary

```mermaid
flowchart TD
    Query["Osquery table query"] --> Constraints["Apply QueryContext constraints"]
    Constraints --> System["Collect Darwin-native records"]
    System --> Normalize["Normalize strings, counters, states, and addresses"]
    Normalize --> Guard["Apply bounds and permission checks"]
    Guard --> Output["Return QueryData or TableRows"]
```

## Maintenance Notes

When changing this module, preserve the ownership contracts around CUPS and Core Foundation objects, the cleanup of Mach task ports, and the bounds around recursive or iterative native APIs. Changes to packed BOM structures should be validated against the BOM binary layout. Changes to process or socket fields should account for Darwin SDK differences and the possibility that a process or descriptor disappears between enumeration and detail lookup.
