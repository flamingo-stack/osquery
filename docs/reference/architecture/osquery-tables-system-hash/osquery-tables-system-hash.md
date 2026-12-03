# Osquery Tables System Hash

The Osquery Tables System Hash module implements the `hash` virtual table. It resolves file and directory constraints, hashes regular files with MD5, SHA-1, and SHA-256, and returns one row per selected file. To avoid repeated I/O, it maintains a process-local least-recently-used cache that invalidates entries when file metadata changes.

The implementation is platform-aware, supports namespace-scoped queries, and can be configured to bypass the global cache when fresh hashing is required.

## Purpose and Scope

The Osquery Tables System Hash module is responsible for the table-generation path for file hashes. Its responsibilities are to:

- Accept `path` and `directory` query constraints.
- Expand supported `LIKE` path patterns into concrete filesystem paths.
- Restrict results to regular files.
- Calculate MD5, SHA-1, and SHA-256 values through the hashing subsystem.
- Reuse hashes when the cached file identity, modification time, and size still match.
- Return file location, digest, and namespace-related columns in the table row.
- Log failures when a target cannot be inspected with `stat`.

The module does not recursively walk directory trees. A directory constraint enumerates regular files directly within the specified directory.

## Architecture Overview

The module sits between osquery's virtual-table query engine and the filesystem and hashing utilities. Query constraints determine the input set, while `FileHashCache` determines whether each file needs to be read again.

```mermaid
flowchart LR
    QueryEngine["Virtual table query engine"] --> QueryContext["QueryContext constraints"]
    QueryContext --> HashGenerator["Hash generation pipeline"]
    HashGenerator --> PathResolver["Path and glob resolver"]
    HashGenerator --> FileSystem["Filesystem metadata and enumeration"]
    HashGenerator --> Cache["FileHashCache"]
    Cache --> Hashing["Multi-hash calculation"]
    Hashing --> Rows["Dynamic table rows"]
    Rows --> QueryEngine
    Namespace["Namespace execution"] -.-> HashGenerator
    Logger["Glog logger"] -.-> Cache
```

### Core Components

| Component | Responsibility |
| --- | --- |
| `FileHashCache` | Stores file metadata and the corresponding `MultiHashes` value, with LRU eviction. |
| `stat` | Platform filesystem metadata structure used to compare the current file with a cached entry. |
| `MultiHashes` | Hashing result structure containing MD5, SHA-1, SHA-256, and the hash mask. |
| `QueryContext` | Supplies parsed constraints and an optional per-query cache. |
| `genHashImpl` | Resolves constraints, enumerates files, and assembles result rows. |
| `genHashForFile` | Obtains hashes for one file and maps them to table columns. |
| `expandFSPathConstraints` | Resolves `LIKE` filesystem patterns without canonicalizing the resulting paths. |

The two named core components are declared in `osquery/tables/system/hash.cpp`: `FileHashCache` is the module's cache record and `stat` is the metadata type used by its invalidation logic.

## Query Input and Result Shape

The implementation recognizes two input columns:

- `path`: exact paths supplied with `EQUALS`, plus paths expanded from supported `LIKE` patterns.
- `directory`: directories supplied with `EQUALS`, plus directories expanded from supported `LIKE` patterns.

A query must provide a usable constraint on `path` or `directory` for the implementation to discover files. Each path is checked with Boost Filesystem before hashing. Nonexistent paths, directories supplied as `path`, and other non-regular files are skipped.

Each emitted row contains:

| Column | Meaning |
| --- | --- |
| `path` | Full path of the regular file that was hashed. |
| `directory` | Parent directory for a `path` query, or the constrained directory for a directory enumeration. |
| `md5` | MD5 digest returned by the hashing subsystem. |
| `sha1` | SHA-1 digest returned by the hashing subsystem. |
| `sha256` | SHA-256 digest returned by the hashing subsystem. |
| `pid_with_namespace` | The literal value `0` in this implementation. |

The hash result is represented internally by `MultiHashes`, whose digest fields are moved into the dynamic row. The `mask` field identifies the requested hash set internally but is not emitted as a table column here.

## Request Processing Flow

```mermaid
flowchart TD
    Start["Hash table request"] --> NamespaceCheck{{"Namespace constraint?"}}
    NamespaceCheck -->|"yes"| NamespaceRun["Generate within namespace"]
    NamespaceCheck -->|"no"| DirectRun["Generate directly"]
    NamespaceRun --> Implementation["genHashImpl"]
    DirectRun --> Implementation
    Implementation --> PathConstraints["Read path EQUALS constraints"]
    PathConstraints --> ExpandPaths["Expand path LIKE patterns"]
    ExpandPaths --> PathLoop["Inspect each candidate path"]
    PathLoop --> RegularPath{{"Regular file?"}}
    RegularPath -->|"yes"| OneFile["Generate row for file"]
    RegularPath -->|"no"| DirectoryConstraints["Read directory EQUALS constraints"]
    OneFile --> DirectoryConstraints
    DirectoryConstraints --> ExpandDirectories["Expand directory LIKE patterns"]
    ExpandDirectories --> DirectoryLoop["Inspect each candidate directory"]
    DirectoryLoop --> RegularDirectory{{"Directory?"}}
    RegularDirectory -->|"yes"| Enumerate["Enumerate direct children"]
    RegularDirectory -->|"no"| Complete["Return results"]
    Enumerate --> ChildCheck{{"Regular child file?"}}
    ChildCheck -->|"yes"| OneFile
    ChildCheck -->|"no"| DirectoryLoop
    DirectoryLoop --> Complete
```

The path phase runs before the directory phase. If the same file is selected by both phases, the code does not perform an explicit result deduplication step; cache reuse can avoid recalculating the digest, but a row may still be produced for each selection path through the generation loops.

## Hash Acquisition

For each selected file, `genHashForFile` follows one of two strategies.

### Global Cache Enabled

This is the default behavior because `disable_hash_cache` defaults to `false`.

1. `FileHashCache::load` acquires a write lock for the process-local cache.
2. The file is inspected with `stat`.
3. A missing cache entry causes all three digests to be calculated.
4. An existing entry is validated against inode, modification time, and size.
5. A valid entry returns the stored `MultiHashes` value.
6. An invalid entry is recalculated and replaces the stored metadata and digests.

A failed `stat` operation is logged at warning level and returns `false` from `FileHashCache::load`. The row-generation function does not inspect that return value before constructing its row, so callers should treat filesystem access failures as a potentially incomplete hash result rather than as a query-wide failure.

### Global Cache Disabled

When `disable_hash_cache` is `true`, the global cache is bypassed. The function first checks the `QueryContext` cache so that the same content is not hashed twice during one query. If no per-query value exists, it calculates the three digests directly, waits for the configured delay, and stores the row holder in the query context.

The delay is controlled by the hidden `hash_delay` flag and defaults to 20 milliseconds. This path is intended to reduce repeated work inside a query while avoiding reuse across separate queries.

## Cache Design

`FileHashCache` stores the following values for each path:

| Field | Use |
| --- | --- |
| `path` | Cache key and eviction identity. |
| `file_inode` | Detects replacement or relocation of a file at the same path. |
| `file_mtime` | Detects ordinary content or metadata updates that change modification time. |
| `file_size` | Additional change detection when inode and modification time are insufficient. |
| `cache_access_time` | LRU ordering timestamp. |
| `hashes` | The cached `MultiHashes` result. |

```mermaid
flowchart TD
    Request["File hash request"] --> Stat["Read current stat metadata"]
    Stat --> Lookup["Look up path in cache"]
    Lookup --> Present{{"Cached entry exists?"}}
    Present -->|"no"| Capacity{{"Cache at capacity?"}}
    Capacity -->|"yes"| Evict["Remove up to five LRU entries"]
    Capacity -->|"no"| Calculate["Calculate MD5, SHA-1, SHA-256"]
    Evict --> Calculate
    Present -->|"yes"| Compare["Compare inode, mtime, and size"]
    Compare --> Valid{{"Metadata unchanged?"}}
    Valid -->|"yes"| Reuse["Reuse cached digests and refresh access time"]
    Valid -->|"no"| Calculate
    Calculate --> Store["Store metadata and digests"]
    Store --> Return["Return MultiHashes"]
    Reuse --> Return
```

The maximum cache size is controlled by `hash_cache_max`, which defaults to 500 entries. When an insertion would reach the configured limit, the implementation removes up to `kHashCacheEvictSize` entries, whose value is 5. The cache uses a map for path lookup and a heap of pointers to cache records for eviction ordering.

Access to the cache's static map and LRU vector is serialized by a `Mutex` and `WriteLock`. This protects concurrent table requests, although hashing itself occurs while the lock is held and therefore can serialize cache loads and recalculations.

## Constraint Expansion and File Selection

`expandFSPathConstraints` asks `QueryContext` to expand `LIKE` constraints for a named column. Each pattern is passed to `resolveFilePattern` with `GLOB_ALL` and `GLOB_NO_CANON`. Successfully resolved paths are inserted into a set, which removes duplicate expanded strings before the generation loop.

The implementation handles constraints in two separate passes:

1. `path` constraints are treated as candidate files. Only regular files are processed, and the row's `directory` is derived from the path's parent.
2. `directory` constraints are treated as candidate directories. Direct children are enumerated, and only regular child files are processed.

The directory pass is not recursive. Symbolic links and special files are subject to the behavior of the filesystem's regular-file check and are not independently forced into the result set.

## Namespace Handling

`genHash` checks `hasNamespaceConstraint(context)`. If a namespace constraint is present, it delegates to `generateInNamespace` with the table name `hash` and `genHashImpl` as the worker. Without a namespace constraint, it creates a `GLOGLogger` and invokes `genHashImpl` directly.

This keeps namespace routing outside the file-selection and caching logic. The same constraint expansion and row-generation behavior is used after the namespace wrapper selects the execution context.

## Configuration Flags

| Flag | Default | Visibility | Effect |
| --- | ---: | --- | --- |
| `disable_hash_cache` | `false` | Public | Bypasses the process-wide `FileHashCache`; a per-query cache still prevents duplicate hashing within one query. |
| `hash_cache_max` | `500` | Public | Sets the maximum number of process-wide cached file entries. |
| `hash_delay` | `20` milliseconds | Hidden | Adds a delay after direct hashing when the global cache is disabled. |
| `read_max` | Declared externally | Defined elsewhere | Available to the compilation unit through a declaration, but not directly used by the shown hash implementation. |

Changing `hash_cache_max` affects future insertion and eviction decisions. It does not itself clear entries already stored in the static cache.

## Failure and Consistency Considerations

- A file that cannot be `stat`ed produces a warning through the supplied logger and cannot provide a valid cached result.
- Hash invalidation relies on inode, modification time, and size. Filesystems or workflows that alter content without changing those metadata values can make a cached digest stale until the cache is disabled or otherwise displaced.
- Hash calculation requests MD5, SHA-1, and SHA-256 together through `hashMultiFromFile`, so one selected file produces all three digest columns.
- The process-wide cache is in memory. It is not persistent across process restarts.
- The cache is keyed by the path string, so equivalent paths that are not normalized to the same string can occupy separate entries.
- Directory enumeration only visits immediate children, which bounds the work for a request but does not provide recursive inventory.
- The code reports `pid_with_namespace` as `0`; consumers should not interpret this column as a dynamically discovered process identifier in this table implementation.

## Source Location

The implementation is in [`osquery/tables/system/hash.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/hash.cpp). The module uses the repository's hashing, filesystem, table, logging, mutex, and namespace execution facilities rather than defining those subsystems itself.

## Summary

The Osquery Tables System Hash module is a constrained file-hashing adapter. It converts explicit file or directory predicates into regular-file rows, calculates three standard digests, and uses metadata-aware caching to reduce repeated reads. Its principal stateful component is `FileHashCache`; its principal execution path is `genHash` to `genHashImpl` to `genHashForFile`.
