# Database Core

The Database Core component implements osquery's database abstraction in `osquery/database/database.cpp`. It separates callers from the backing store through the `DatabasePlugin` registry and the `IDatabaseInterface` adapter represented by `OsqueryDatabase`.

## Responsibilities

- Register and dispatch database plugins under the `database` registry.
- Select persistent `rocksdb` storage or the `ephemeral` fallback during initialization.
- Provide typed reads and writes, batch writes, key deletion, range deletion, and prefix scans.
- Coordinate resets with reader/writer locking.
- Route calls from external registries through registry requests because extensions do not own database instances.
- Maintain database version migrations and diagnostic dumping.

## Architecture

```mermaid
flowchart LR
    Caller["Osquery Component"] --> Interface["IDatabaseInterface"]
    Interface --> Helpers["Database Helper Functions"]
    Helpers --> Registry["Database Registry"]
    Registry --> Plugin["Active DatabasePlugin"]
    Plugin --> Persistent["rocksdb Plugin"]
    Plugin --> Fallback["ephemeral Plugin"]
```

## Storage Domains And Controls

The core defines domains for `configurations`, `queries`, `events`, `logs`, `carves`, `distributed`, `distributed_running`, and `query_performance`. The `database_path` flag controls disk-backed storage, `db_path` aliases it, `disable_database` selects the in-memory plugin, and `database_dump` prints known-domain contents.

The database version is stored at `configurations/results_version`. Initialization retries persistent plugin activation up to 25 times with a 200-millisecond delay. Testing initialization explicitly enables the ephemeral plugin, permits opening it, and resets it.

## Request Protocol

The registry action protocol supports `get`, `put`, `putBatch`, `remove`, `remove_range`, `scan`, and `reset`. Batch input is JSON containing string values. Invalid actions, missing required fields, malformed JSON, and invalid ranges return failure `Status` objects.

```mermaid
sequenceDiagram
    participant Caller
    participant Core as "Database Core"
    participant Registry
    participant Plugin

    Caller->>Core: set or get domain and key
    Core->>Core: validate initialization and domain
    Core->>Registry: dispatch action
    Registry->>Plugin: invoke plugin method
    Plugin-->>Registry: status and value
    Registry-->>Core: result
    Core-->>Caller: result
```

## Reset And Fallback

Normal operations acquire a read lock on the database reset mutex. Reset acquires the write lock, marks the database uninitialized, tears down and sets up the plugin, then marks it initialized again. If setup fails, the registry activates `ephemeral` and reports the failure, preventing a failed persistent backend from leaving the registry without an active implementation.

## Migrations

Version 0 query values are converted from Boost property-tree JSON to RapidJSON-compatible values. Version 1 event keys containing `.audit.` are renamed to `.auditeventpublisher.`. Each migration advances `results_version` only after its data transformation succeeds.

## Source

The implementation is [database.cpp](https://github.com/flamingo-stack/osquery/blob/main/osquery/database/database.cpp).