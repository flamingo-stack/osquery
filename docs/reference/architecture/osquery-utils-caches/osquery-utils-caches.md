# Osquery Utils Caches

The Osquery Utils Caches module provides a small, header-oriented least-recently-used (LRU) cache for C++ code in osquery. Its `LRU` template combines an unordered map for key lookup with a linked list that records recency. Successful lookups and insertions promote entries to the front of the recency queue, while entries at the back are discarded when the configured capacity is exceeded.

The module currently exposes one core implementation component, `ValueAndIterType`, inside the `LRU` template. The surrounding cache behavior is declared in `osquery/utils/caches/lru.h` and completed by the included `osquery/utils/caches/lru-impl.h` implementation file.

## Purpose and Scope

The Osquery Utils Caches module is intended for bounded, in-memory reuse of values keyed by an arbitrary hashable key type. It is useful when callers want to avoid repeating an expensive computation or lookup while ensuring that the cache does not grow beyond a fixed capacity.

The cache is deliberately generic:

- `KeyType` may be any type supported by the configured `std::unordered_map`.
- `ValueType` is stored by value inside the cache.
- Capacity is supplied when the cache is constructed and remains constant afterward.
- The public lookup methods return pointers to cached values rather than mutable references.
- The `has` method checks membership without changing recency.

The module does not define persistence, serialization, expiration by time, synchronization, or automatic refresh behavior. Those policies remain the responsibility of the caller.

## Architecture Overview

The cache has two coordinated data structures. `map_` associates each key with its cached value and an iterator into `queue_`. `queue_` stores keys from most recently used at the front to least recently used at the back.

```mermaid
flowchart LR
    Caller["Cache caller"] --> API["LRU public API"]
    API --> Map["map_: unordered_map"]
    API --> Queue["queue_: list of keys"]
    Map --> Entry["ValueAndIterType"]
    Entry --> Value["Cached value"]
    Entry --> Iterator["Queue iterator"]
    Queue --> Recent["Front: most recently used"]
    Queue --> Old["Back: least recently used"]
```

### Core Component: ValueAndIterType

`ValueAndIterType` is a nested structure within `LRU<KeyType_, ValueType_>`:

```cpp
struct ValueAndIterType {
  ValueType value;
  typename QueueType::iterator iter;
};
```

It stores the value associated with a key and an iterator pointing to that key's position in the recency list. Keeping the iterator with the map entry allows an implementation to reposition an existing entry without searching the list.

The type is exposed as a public nested alias target through the `LRU` template and is the module tree's core indexed component:

`osquery.osquery.utils.caches.lru::ValueAndIterType`

### Internal Representation

The `LRU` template defines the following implementation aliases:

| Alias | Representation | Responsibility |
| --- | --- | --- |
| `KeyType` | `KeyType_` | Type used for lookup and queue entries |
| `ValueType` | `ValueType_` | Type stored in each cache entry |
| `QueueType` | `std::list<KeyType>` | Recency ordering with stable iterators |
| `MapType` | `std::unordered_map<KeyType, ValueAndIterType>` | Key-to-value and key-to-queue-position index |

The list and map form a coupled structure. Every resident map entry has a corresponding key in the list, and its stored iterator identifies that list position. The private `evict` helper removes the key at the back of the list from both structures.

## Data Flow

A cache operation updates the map and recency queue according to the operation type.

```mermaid
flowchart TD
    Start["Caller supplies key"] --> Operation{"Operation type?"}
    Operation -->|"insert"| Insert["Store or replace value"]
    Operation -->|"get"| Lookup["Search map"]
    Operation -->|"has"| Membership["Check map membership"]
    Insert --> Promote["Move key to queue front"]
    Promote --> Capacity["Compare size with capacity"]
    Capacity -->|"Within capacity"| ReturnInsert["Return const value pointer"]
    Capacity -->|"Over capacity"| Evict["Remove queue back entry"]
    Evict --> ReturnInsert
    Lookup -->|"Found"| Refresh["Promote key to queue front"]
    Refresh --> ReturnGet["Return const value pointer"]
    Lookup -->|"Not found"| Miss["Return nullptr"]
    Membership --> Bool["Return boolean without reordering"]
```

## Public API

### Construction

```cpp
explicit LRU(std::size_t capacity);
```

The constructor creates a cache with a fixed capacity. The capacity is stored as a constant member, so changing the limit requires creating another cache instance.

### Insert

```cpp
ValueType const* insert(const KeyType& key, ValueType value);
```

`insert` adds a key and value to the cache. The key is accepted by constant reference, while the value is passed by value and stored in the cache. The documented behavior is:

- A new key becomes the most recently used entry.
- An existing key is replaced with the new value.
- The inserted or replaced key is promoted to the front of the queue.
- If the operation causes the cache to exceed capacity, the least recently used entry at the queue back is evicted.
- The method returns a constant pointer to the cached value.

Because the cache owns the stored value, callers should not retain the returned pointer across operations that can replace entries, evict entries, or otherwise change the underlying map.

### Get

```cpp
ValueType const* get(const KeyType& key);
```

`get` searches for a key. On a hit, it promotes the key to the front of the recency queue and returns a constant pointer to the stored value. On a miss, it returns `nullptr`.

A successful `get` is therefore both a read and a recency update. Code that only needs to test membership should use `has` instead.

### Has

```cpp
bool has(const KeyType& key) const;
```

`has` reports whether a key is present in the map. Unlike `get`, it does not change the key's position in the recency queue. This makes it appropriate for a non-mutating membership check, but it should not be used as a replacement for `get` when the caller also needs the cached value.

### Size and Capacity

```cpp
std::size_t size() const noexcept;
std::size_t capacity() const noexcept;
```

`size` returns the number of currently cached elements, which is the size of `map_`. `capacity` returns the configured maximum size. Both accessors are constant and non-throwing as declared in the header.

## Recency and Eviction Model

The queue uses a front-to-back ordering:

1. The front contains the most recently used key.
2. The back contains the least recently used key.
3. Insertion promotes the affected key to the front.
4. A successful `get` promotes the accessed key to the front.
5. `has` does not promote a key.
6. Eviction removes the key at the back and then removes its map entry.

```mermaid
flowchart LR
    New["New or accessed key"] --> Front["Queue front"]
    Front --> Middle["Older entries"]
    Middle --> Back["Queue back"]
    Back --> Remove["Evict when capacity is exceeded"]
```

This policy favors recently used values. Repeatedly accessed entries move toward the front and are less likely to be evicted than entries that have not been accessed recently.

## Operation Characteristics

The data structure is designed around constant-time average lookup and constant-time list repositioning:

| Operation | Primary structures | Expected behavior |
| --- | --- | --- |
| `insert` for a new key | Map and list | Average constant-time indexing plus constant-time list insertion and possible eviction |
| `insert` for an existing key | Map and list | Replace the value and reposition the existing list entry |
| `get` hit | Map and list | Average constant-time lookup and constant-time promotion |
| `get` miss | Map | Average constant-time lookup |
| `has` | Map | Average constant-time lookup without recency mutation |
| `size` | Map | Constant-time size query |
| `capacity` | Stored scalar | Constant-time access |

The lookup characteristics depend on the usual hashing assumptions of `std::unordered_map`, including a suitable hash function and acceptable collision behavior.

## Process Flow: Cache Access

The following sequence illustrates the hit and miss paths for `get`.

```mermaid
sequenceDiagram
    participant Caller
    participant LRU as LRU cache
    participant Map as Map index
    participant Queue as Recency queue
    Caller->>LRU: get(key)
    LRU->>Map: Find key
    alt Key is present
        Map-->>LRU: Value and queue iterator
        LRU->>Queue: Move key to front
        LRU-->>Caller: Const value pointer
    else Key is absent
        Map-->>LRU: No entry
        LRU-->>Caller: nullptr
    end
```

## Invariants

Correctness depends on maintaining the relationship between the two internal containers:

- Each key in `map_` has one corresponding key in `queue_`.
- Each `ValueAndIterType::iter` points to the corresponding key in `queue_`.
- The value stored in a map entry is the value returned for that key.
- The queue's back identifies the entry eligible for LRU eviction.
- `size()` reflects the number of map entries and therefore the number of cached values.

The private `evict` method reflects this ownership model by erasing the back key from `map_` before removing it from `queue_`.

## Usage Considerations

### Value Ownership

Values are copied or moved into the cache according to the `insert` parameter and the implementation. The cache owns the stored value after insertion. Callers should select a `ValueType` whose copy and move behavior is appropriate for the expected cache workload.

### Returned Pointer Lifetime

`insert` and `get` return `ValueType const*`. The pointer is intended for immediate or short-lived read access. Callers should not assume it remains valid after operations that can replace or evict the entry, or after operations that may cause the underlying unordered map to reorganize its storage.

### Capacity Planning

Capacity is a hard bound on the intended number of resident entries. A small capacity limits memory use but may increase misses. A larger capacity can improve hit rates at the cost of retaining more values. The appropriate value depends on the size of `ValueType`, key cardinality, and access locality.

### Thread Safety

The header does not expose synchronization and does not document concurrent access guarantees. Callers should provide external synchronization when a cache instance is accessed concurrently and at least one operation can mutate it, including `insert` and a successful `get` because a hit changes recency.

### Hashability

`KeyType` is used by `std::unordered_map`, so it must be usable as an unordered-map key with an available hash and equality operation. Platform-specific key types may require an explicit hash specialization or custom map-related support before they can be used with this template.

## Integration Boundary

The module is a utility layer rather than a platform-specific table or event implementation. It can be consumed by higher-level osquery components that need bounded memoization, but the provided module tree identifies no direct child modules or additional cache-specific components. Platform behavior, query execution, event delivery, and table-specific policies remain outside this module.

The implementation is included from the public header:

```cpp
#include <osquery/utils/caches/lru-impl.h>
```

This arrangement keeps the template implementation available to translation units that instantiate `LRU` with different key and value types.

## Source Reference

The primary declaration is available in the repository source at [`osquery/utils/caches/lru.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/caches/lru.h). The declaration includes the public API, the map-and-list representation, the eviction helper, and the inclusion of the template implementation.

## Summary

Osquery Utils Caches supplies a fixed-capacity, generic LRU cache. Its `LRU` template uses `std::unordered_map` for average constant-time key lookup and `std::list` for stable recency ordering. `ValueAndIterType` joins each stored value to its list position, allowing cache hits and insertions to promote entries efficiently. The design is intentionally focused: it provides bounded in-memory storage and recency-based eviction while leaving synchronization, persistence, expiration, and domain-specific refresh behavior to its callers.
