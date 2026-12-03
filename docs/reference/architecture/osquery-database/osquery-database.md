# Osquery Database

The Osquery Database module provides osquery's storage abstraction for configuration state, scheduled-query data, event state, logs, carves, distributed-query metadata, and query-performance information. It exposes a registry-backed `DatabasePlugin` interface, a process-wide facade through `IDatabaseInterface`, and an in-memory fallback for tests or deployments that disable persistence.

The module is deliberately domain-oriented: callers provide a domain and key rather than depending directly on RocksDB or another storage engine. The active plugin can therefore change without changing callers.

## Module Scope

The Osquery Database module contains two implementation layers:

- [Database Core](database_core_overview.md) defines the plugin dispatch path, public database facade, lifecycle state, reset synchronization, migration support, command-line controls, and supported storage domains.
- [Ephemeral Storage](ephemeral_storage_overview.md) implements the built-in non-persistent plugin used when persistent storage is disabled and during database-focused tests.

The persistent plugin named `rocksdb` is selected by the core, but its implementation is outside the supplied components. This document therefore describes the selection contract and integration boundary rather than attributing RocksDB internals to this module.

## Architecture Overview

```mermaid
flowchart LR
    Caller["Core or Extension Caller"] --> Facade["IDatabaseInterface Facade"]
    Facade --> Helpers["Database Helper Functions"]
    Helpers --> Registry["Database Registry"]
    Registry --> Active["Active Database Plugin"]
    Active --> Persistent["Persistent Plugin: rocksdb"]
    Active --> Ephemeral["Ephemeral Plugin"]
    Persistent --> Store["Persistent Backing Store"]
    Ephemeral --> Memory["Process Memory"]
    Reset["Reset and Lifecycle Control"] --> Registry
    Migration["Version Migration"] --> Helpers
```

## Runtime Responsibilities

### Storage Abstraction

The core registers a `DatabasePlugin` registry under the `database` name. Callers can read and write string or integer values, write batches, delete individual keys or inclusive key ranges, and scan keys by prefix. Calls are routed to whichever plugin is active.

The abstraction keeps storage organized into well-known domains:

| Domain | Intended contents |
| --- | --- |
| `configurations` | Persistent settings, including the database schema version |
| `queries` | Scheduled-query state and query results |
| `events` | Eventing state and publisher data |
| `logs` | Logger state and persisted log data |
| `carves` | Carving metadata and state |
| `distributed` | Distributed-query data |
| `distributed_running` | In-flight distributed-query data |
| `query_performance` | Query-performance records |

These names are implementation constants, not a SQL schema. The active backend is responsible for storing values under the supplied domain and key.

### Lifecycle and Safety

Database initialization selects `ephemeral` when the `disable_database` flag is enabled; otherwise it selects `rocksdb`. Persistent initialization retries up to 25 times with a 200-millisecond delay, which accommodates another process releasing its whole-process database lock. A reset takes the write side of a reader/writer mutex, while normal operations take the read side. This prevents database replacement from racing with reads and writes.

If a reset cannot reinitialize the active plugin, the registry falls back to `ephemeral`. External registries, such as extension processes, do not host a database directly; their helper calls are serialized as registry requests to the internal database plugin.

### Version Migration

The core stores the database version under `configurations/results_version`. A missing version is treated as version 0. The current migration path includes:

1. Version 0 to 1: convert legacy query values from Boost property-tree JSON to RapidJSON-compatible arrays.
2. Version 1 to 2: rename event keys containing `.audit.` to `.auditeventpublisher.` and remove the old key after a successful copy.

Each successful migration persists the next version. Migration failures preserve diagnostic status and prevent the version marker from being advanced incorrectly.

## Data Flow

```mermaid
sequenceDiagram
    participant Caller as "Database Caller"
    participant Facade as "Database Facade"
    participant Registry as "Database Registry"
    participant Plugin as "Active Plugin"
    participant Store as "Storage"

    Caller->>Facade: Read or write domain and key
    Facade->>Facade: Validate domain and initialization
    Facade->>Registry: Dispatch database action
    Registry->>Plugin: Invoke get, put, scan, or remove
    Plugin->>Store: Read or mutate backing data
    Store-->>Plugin: Return value or status
    Plugin-->>Registry: Return status
    Registry-->>Facade: Return result
    Facade-->>Caller: Return value or error
```

## Public Operations

The `OsqueryDatabase` adapter exposes the following operations through `IDatabaseInterface`:

- `getDatabaseValue`: retrieve a string or integer value.
- `setDatabaseValue`: store a string or integer value.
- `setDatabaseBatch`: store multiple string values in one plugin call.
- `deleteDatabaseValue`: remove one key.
- `deleteDatabaseRange`: remove keys between a low and high bound.
- `scanDatabaseKeys`: enumerate keys, optionally constrained by a prefix and maximum count.

The lower-level registry protocol supports `get`, `put`, `putBatch`, `remove`, `remove_range`, `scan`, and `reset` actions. Missing actions, missing values for `put`, malformed batch JSON, invalid batch value types, and incomplete ranges return failure statuses rather than silently performing a partial operation.

## Operational Controls

The core defines these controls:

- `database_path`: path used by a disk-backed plugin, defaulting beneath `OSQUERY_DB_HOME`.
- `db_path`: alias for `database_path`.
- `database_dump`: requests dumping all known domains and values.
- `disable_database`: selects the in-memory plugin instead of persistent storage.

The dump operation scans each known domain and writes readable `domain[key]: value` records to standard output. It is intended for diagnostics and does not alter stored data.

## Ephemeral Storage Behavior

The ephemeral plugin stores values in nested ordered maps keyed by domain and key. Values retain either string or integer type, so a read using the wrong type returns a type error. Setup clears all existing data, making reset deterministic and ensuring tests do not inherit state from an earlier run.

Single-key removal is idempotent. Range removal validates that the lower bound is not greater than the upper bound, then removes keys whose ordered names fall within the inclusive range. Scans return keys in map order, apply an optional prefix, and stop after the requested maximum when that maximum is nonzero.

## Failure and Fallback Model

The module uses `Status` values for expected operational failures. A missing domain is rejected by the public helper functions. Calls attempted before initialization throw a runtime exception because they indicate a lifecycle programming error rather than a backend response. A failed persistent reset causes the registry to activate the ephemeral plugin, allowing osquery to continue with non-persistent state while reporting the reset failure.

## Integration Boundaries

The module depends on the registry system for plugin discovery and dispatch, the flags subsystem for runtime controls, logging for diagnostics, JSON conversion utilities for batch requests and migrations, and process utilities for initialization retry delays. It is consumed by higher-level osquery components that need durable or temporary state; those consumers should use `IDatabaseInterface` or the helper functions rather than binding to a concrete storage plugin.

For the supplied implementation sources, see [`database.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/database/database.cpp) and [`ephemeral.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/database/ephemeral.cpp).

## Maintenance Considerations

When adding a domain, update the domain list if diagnostic dumps or migration logic should include it. When changing the value format, add an explicit version migration and only advance `results_version` after the migration succeeds. Changes to reset, initialization, or plugin selection must preserve the reader/writer locking contract and the extension-process dispatch behavior.
