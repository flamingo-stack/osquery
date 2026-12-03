# Osquery System Usersgroups Windows

The Osquery System Usersgroups Windows module defines the in-memory data model and indexed caches used to represent Windows users and groups. It stores identity attributes, supports lookups by numeric identifiers and security identifiers, and provides generation-based reconciliation so entries that disappear from the operating system can be removed safely.

The module is centered on two public records, `User` and `Group`, and two cache managers, `UsersCache` and `GroupsCache`. The implementation is declared in [`users_groups_cache.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/system/usersgroups/windows/users_groups_cache.h).

## Purpose and Scope

The Osquery System Usersgroups Windows module provides four related capabilities:

- A normalized `User` record for Windows account identity and profile metadata.
- A normalized `Group` record for Windows group identity and descriptive metadata.
- Thread-safe caches that maintain the latest observed users and groups.
- Secondary indexes for efficient lookup by UID, GID, SID, or group name.

The module does not itself define operating-system enumeration. Instead, callers supply initial records and subsequent observations through the cache lifecycle. The included Windows users-and-groups helper header provides the platform type context for Windows identifiers such as `DWORD`.

## Architectural Overview

The cache layer sits between a Windows enumeration or table-generation path and consumers that need user or group records. A full refresh inserts or updates observations, advances the generation, and then removes records not observed in that refresh.

```mermaid
flowchart TD
    Source["Windows user and group observations"] --> UserCache["UsersCache"]
    Source --> GroupCache["GroupsCache"]
    UserCache --> UserIndexes["UID and SID indexes"]
    GroupCache --> GroupIndexes["GID, SID, and name indexes"]
    UserCache --> UserQueries["User lookup operations"]
    GroupCache --> GroupQueries["Group lookup operations"]
    UserQueries --> Consumers["Windows system-table consumers"]
    GroupQueries --> Consumers
```

### Component Responsibilities

| Component | Responsibility | Stored identity key | Supported lookups |
| --- | --- | --- | --- |
| `User` | Represents one Windows user record | SID for update identity | UID, SID, all users |
| `Group` | Represents one Windows group record | SID for update identity | GID, SID, name, all groups |
| `UsersCache` | Owns user records and user indexes | User SID | `getUsersByUid`, `getUserBySid`, `getAllUsers` |
| `GroupsCache` | Owns group records and group indexes | Group SID | `getGroupsByGid`, `getGroupBySid`, `getGroupByName`, `getAllGroups` |

## Data Model

### User Record

`User` contains the following fields:

- `generation`: The refresh generation in which the record was last observed.
- `uid`: A 32-bit numeric user identifier. It defaults to the maximum representable `uint32_t` value when no identifier has been assigned.
- `gid`: A 32-bit numeric primary-group identifier, with the same sentinel default as `uid`.
- `sid`: The Windows security identifier used as the stable update key.
- `username`: The account name.
- `description`: Descriptive account metadata.
- `type`: The account type classification.
- `directory`: The associated user directory or profile location.

Two `User` values compare equal when all identity and descriptive fields except `generation` match. Generation is intentionally excluded so that refresh bookkeeping does not make an otherwise unchanged record unequal.

### Group Record

`Group` contains the following fields:

- `generation`: The refresh generation in which the record was last observed.
- `gid`: A 32-bit numeric group identifier, defaulting to the maximum `uint32_t` value when unset.
- `sid`: The Windows security identifier used as the stable update key.
- `groupname`: The group name used for name-based lookup.
- `comment`: Descriptive group metadata.

Two `Group` values compare equal when `gid`, `sid`, `groupname`, and `comment` match. As with `User`, `generation` is excluded from equality.

## Cache Internals

Both cache classes combine a contiguous record store with lookup indexes. The record vectors own the cached values, while the indexes map lookup keys to positions in those vectors.

```mermaid
classDiagram
    class User {
        uint32 generation
        uint32 uid
        uint32 gid
        string sid
        string username
        string description
        string type
        string directory
    }
    class Group {
        uint32 generation
        uint32 gid
        string sid
        string groupname
        string comment
    }
    class UsersCache {
        vector~User~ cached_users_
        multimap~DWORD, size_t~ uid_cache_index_
        map~string, size_t~ sid_cache_index_
        atomic~uint32~ current_generation_
        mutex cache_mutex_
    }
    class GroupsCache {
        vector~Group~ cached_groups_
        multimap~DWORD, size_t~ gid_cache_index_
        map~string, size_t~ sid_cache_index_
        map~string, size_t~ name_cache_index_
        atomic~uint32~ current_generation_
        mutex cache_mutex_
    }
    UsersCache --> User
    GroupsCache --> Group
```

### User Indexes

`UsersCache` maintains:

- `UidCacheIndex`: An unordered multimap from a Windows `DWORD`-compatible UID to a record position. A multimap permits multiple user records to share a numeric UID.
- `SidCacheIndex`: An unordered map from SID text to a record position. SID lookup identifies the current record for update and retrieval.
- `cached_users_`: The authoritative vector of `User` values.

The public `getUsersByUid` method returns a vector because UID lookup can produce more than one record.

### Group Indexes

`GroupsCache` maintains:

- `GidCacheIndex`: An unordered multimap from GID to a record position.
- `SidCacheIndex`: An unordered map from SID text to a record position.
- `GroupnameCacheIndex`: An unordered map from group name to a record position.
- `cached_groups_`: The authoritative vector of `Group` values.

GID lookup returns a vector for the same reason as UID lookup. SID and name lookup return an optional single record because those indexes map each key to one position.

## Refresh and Reconciliation Lifecycle

The cache lifecycle is designed for complete snapshots. A caller should initialize the cache once, then apply each complete observation set as a generation-based refresh.

```mermaid
flowchart TD
    Start["Begin full refresh"] --> Advance["increaseGeneration"]
    Advance --> Observe["Enumerate current Windows records"]
    Observe --> UpdateUser["updateUser or updateGroup"]
    UpdateUser --> More{{"More records?"}}
    More -->|"Yes"| Observe
    More -->|"No"| Cleanup["cleanupExpiredUsers or cleanupExpiredGroups"]
    Cleanup --> Query["Serve indexed lookups"]
    Query --> Start
```

### Initialization

`initializeCache` accepts a vector of initial records and establishes the initial cache state. It is intended for the first population of the user or group cache, before incremental refreshes use generation tracking.

### Updating Records

`updateUser` and `updateGroup` insert a new record or replace the record with the same SID. Updating a record also assigns it the next applicable generation, ensuring that a record seen during the current refresh survives cleanup.

The SID is therefore the logical identity key for both record types. Other fields may change between refreshes without creating a second logical account or group.

### Advancing a Generation

`increaseGeneration` moves the cache into the next refresh generation. It must be called after the previous full update has completed and before the new snapshot is reconciled. The generation is stored atomically, while mutations to the vectors and indexes are protected by the cache mutex.

### Cleaning Up Expired Records

`cleanupExpiredUsers` and `cleanupExpiredGroups` remove entries whose record generation is older than the current generation. An older generation means that the record was not observed during the most recent complete refresh.

Cleanup must happen only after all records from the new snapshot have been passed to the corresponding update method. Calling cleanup between individual updates can remove records that have not yet been visited in the current snapshot.

## Lookup Behavior

The cache APIs expose read-oriented access patterns:

```mermaid
sequenceDiagram
    participant Enumerator as Windows Enumerator
    participant Cache as UsersCache or GroupsCache
    participant Consumer as Query Consumer

    Enumerator->>Cache: increaseGeneration()
    loop For each observed record
        Enumerator->>Cache: updateUser() or updateGroup()
    end
    Enumerator->>Cache: cleanupExpiredUsers() or cleanupExpiredGroups()
    Consumer->>Cache: Lookup by UID, GID, SID, or name
    Cache-->>Consumer: Record vector or optional record
```

- `getUsersByUid(uid)` returns all users associated with the requested UID.
- `getUserBySid(sid)` returns an optional user for the requested SID.
- `getAllUsers()` returns the current user set.
- `getGroupsByGid(gid)` returns all groups associated with the requested GID.
- `getGroupBySid(sid)` returns an optional group for the requested SID.
- `getGroupByName(name)` returns an optional group for the requested group name.
- `getAllGroups()` returns the current group set.

The optional return type distinguishes “no matching record” from a record containing default or empty metadata. Vector-returning methods naturally represent no matches as an empty vector.

## Concurrency and State Safety

Each cache owns a mutable mutex and uses it to coordinate access to the record vector and indexes. This protects compound operations such as updating a record and synchronizing all indexes that point to it. The current generation is atomic, allowing generation state to be read or advanced without making the generation counter itself a data race.

The cache design has two important state invariants:

1. Every index position refers to the corresponding record in its cache vector.
2. A record retained after cleanup has a generation equal to the current refresh generation.

Callers should use the public cache methods rather than modifying records or indexes directly. The indexes are private implementation details, and changing the vector without updating every index would invalidate subsequent lookups.

## Failure and Edge Cases

- An unset numeric identifier uses the maximum `uint32_t` value as a sentinel. Consumers should not interpret that value as a valid account or group identifier without confirming the source data.
- UID and GID indexes are multimaps. A lookup can return multiple records and should not assume uniqueness.
- SID-based updates depend on stable SID text. Changes in unrelated fields should update the existing record rather than create a duplicate.
- Name-based group lookup is represented as a single optional result. Callers should account for an absent result and for any platform-level assumptions about group-name uniqueness.
- Cleanup assumes a complete refresh. Partial enumeration followed by cleanup can incorrectly remove records that were not included in the partial input.
- `clear()` exists to reset cache state, particularly for test isolation. It should not be confused with generation-based cleanup during normal refreshes.

## Operational Flow Summary

```mermaid
flowchart LR
    Snapshot["Complete Windows snapshot"] --> Normalize["Build User and Group records"]
    Normalize --> Refresh["Update cache by SID"]
    Refresh --> Index["Maintain numeric, SID, and name indexes"]
    Index --> Reconcile["Remove records from older generations"]
    Reconcile --> Read["Answer table and lookup requests"]
```

This flow makes the module a reconciliation layer rather than a direct Windows API wrapper. Enumeration code is responsible for obtaining and translating platform data; the Osquery System Usersgroups Windows module is responsible for retaining a coherent, queryable snapshot and expiring records that are no longer present.

## Source Reference

The complete declaration, record definitions, index aliases, lifecycle methods, lookup methods, and synchronization members are available in [`osquery/system/usersgroups/windows/users_groups_cache.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/system/usersgroups/windows/users_groups_cache.h).
