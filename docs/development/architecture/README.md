
# Architecture Overview

## Purpose And Scope

`osquery` (repository [`flamingo-stack/osquery`](https://github.com/flamingo-stack/osquery)) is a cross-platform system-observation engine. It exposes operating-system state as SQL tables and converts host activity, configuration, and scheduled queries into structured, queryable results. The repository combines:

- A portable core for process lifecycle, configuration, SQL execution, storage, logging, and scheduling.
- Platform-specific implementations for Linux, macOS, Windows, and POSIX systems.
- Event publishers and subscribers for filesystem, process, network, audit, hardware, and system-log activity.
- Virtual tables that surface applications, networking, system state, users, packages, certificates, files, and hashes.
- Vendored and generated dependency sources (Augeas, Glog, Gflags, Libgcrypt, Libmagic, Blkid, Libaudit, and others) under `libraries/cmake/source`.
- Development tooling, code generators, benchmarks, and continuous-integration utilities under `tools`.

> This document summarizes how the pieces fit together at a high level. Component-level detail for every module lives under `docs/reference/architecture/`, linked throughout this page.

## Ecosystem Position

The organization's repository graph records **no pinned upstream dependency** and **no downstream consumer** for `osquery` as published Maven/npm/cargo/Go artifacts. This repository builds a standalone C++ binary/library stack (bash, cpp, python) rather than publishing a versioned package another repository pins.

> **Coverage note:** the graph snapshot is **partial** — one repository is not indexed and visible from here. An empty consumer list is therefore not proof that nothing in the wider Flamingo/OpenFrame ecosystem embeds or shells out to osquery; it only means no *pinned artifact* relationship was found.

```mermaid
flowchart LR
    r_osquery["osquery"]
```

## High-Level Architecture

The end-to-end runtime begins with process initialization and configuration loading. Configuration selects plugins, scheduled queries, event subscriptions, logging destinations, and runtime options. SQL statements execute through SQLite-backed virtual tables, while event publishers deliver asynchronous operating-system activity to event subscribers. Results can be persisted, logged, returned through the interactive shell, or transmitted through distributed-query and extension interfaces.

```mermaid
flowchart LR
    Start["Process Initialization"] --> Config["Configuration Manager"]
    Config --> Flags["Runtime Flags and Plugins"]
    Config --> Schedule["Scheduled Queries"]
    Config --> Events["Event Factory"]
    Config --> Logger["Logger Plugins"]
    Schedule --> SQL["SQLite SQL Engine"]
    Shell["Interactive Shell"] --> SQL
    Extensions["Extension Processes"] --> Registry["Plugin and Registry Layer"]
    Registry --> SQL
    SQL --> Tables["Virtual Table Plugins"]
    Tables --> Platform["Platform Adapters"]
    Platform --> Sources["Operating-System Sources"]
    Events --> Publishers["Event Publishers"]
    Publishers --> Subscribers["Event Subscribers"]
    Subscribers --> EventRows["Event Table Rows"]
    EventRows --> SQL
    SQL --> Results["Query Results"]
    Results --> Database["Database Layer"]
    Results --> Logger
    Results --> Distributed["Distributed Query Layer"]
    Distributed --> Remote["Remote Distributed Service"]
```

### Repository Structure

```mermaid
flowchart TD
    Root["osquery Repository"] --> Core["osquery/core"]
    Root --> Config["osquery/config"]
    Root --> SQL["osquery/sql"]
    Root --> Database["osquery/database"]
    Root --> Events["osquery/events"]
    Root --> Tables["osquery/tables"]
    Root --> Plugins["plugins"]
    Root --> Libraries["libraries/cmake/source"]
    Root --> Tools["tools"]
    Core --> Runtime["Lifecycle and Shared Runtime"]
    Config --> Configuration["Configuration Sources and Parsers"]
    SQL --> VirtualTables["SQLite and Virtual Tables"]
    Events --> Eventing["Publishers and Subscribers"]
    Tables --> Inventory["System and Application Inventory"]
    Plugins --> Integrations["Config, Logger, and Distributed Plugins"]
    Libraries --> Vendored["Generated and Vendored Dependencies"]
    Tools --> Development["Code Generation and CI"]
```

## Core Components

| Component | Location | Responsibility |
| --- | --- | --- |
| Osquery Core | `osquery/core` | Process lifecycle, flags, initialization, shutdown coordination, logging contracts, scheduled-query result tracking, host identity, worker supervision (`osquery/core/init.cpp`, `osquery/core/watcher.cpp`, `osquery/core/flags.cpp`). |
| Configuration (Osquery Config) | `osquery/config/config.cpp`, `osquery/config/packs.h` | Loads and validates configuration via `ConfigPlugin`, applies `ConfigParserPlugin` instances, resolves schedules and packs, tracks query performance and denylisting, detects source changes by SHA-1 hash. |
| SQL And Virtual Tables | `osquery/sql` (`sql/sqlite_execution`, `sql/virtual_table_integration`) | SQLite execution layer; bridges SQLite virtual tables to osquery `TablePlugin` implementations under `osquery/tables`. |
| Database | `osquery/database` (`database.cpp`, `ephemeral.cpp`) | Storage abstraction over a `DatabasePlugin` registry; selects persistent `rocksdb` storage or the in-memory `ephemeral` fallback; defines domains for configurations, queries, events, logs, carves, distributed queries, and performance data. |
| Events | `osquery/events` (plus `osquery/events/linux`, `osquery/events/darwin`, `osquery/events/windows`) | Common publisher/subscriber/event-factory contracts; platform integrations for audit, BPF, inotify, udev, syslog (Linux), Disk Arbitration/EndpointSecurity/FSEvents/IOKit/OpenBSM (Darwin), and ETW/NTFS USN Journal/Event Log (Windows). |
| Extensions And Distributed Queries | `osquery/extensions`, `osquery/distributed/distributed.h`, `plugins/distributed` | Process-to-process extension communication, registry routing, extension discovery, health monitoring; request/result contracts for remote SQL work with a TLS-backed transport adapter. |
| Filesystem And Platform Adapters | `osquery/filesystem` | Portable file operations, directory traversal, path matching, metadata access; Linux-specific procfs, mounts, descriptors, namespaces, sockets, and memory inspection. |
| Plugins (Config, Logger, Distributed) | `plugins/config`, `plugins/logger`, `plugins/distributed` | Built-in filesystem-backed configuration plugin, filesystem-backed query/status logging, and the distributed-query transport adapter. |
| Vendored Dependencies | `libraries/cmake/source/*` | Generated, architecture-specific portability headers and configuration for Augeas, Gflags, Glog, Libgcrypt, Libmagic, Libaudit, util-linux/Blkid, and related third-party libraries. |
| Development Tooling | `tools/codegen`, `tools/ci/scripts/cve` | Generates table implementations and structured table API metadata from table specifications; scans third-party library manifests for known CVEs (`tools/ci/scripts/cve/requirements.txt`). |
| Openframe Integration | `openframe/` | `openframe_authorization_manager.cpp`, `openframe_encryption_service.cpp`, `openframe_machine_id_provider.cpp`, `openframe_token_extractor.cpp`, `openframe_token_refresher.cpp` — authorization, encryption, machine identity, and token handling used to integrate osquery with the OpenFrame platform. |

## Data Flow Sequence

The following sequence illustrates a typical scheduled query: configuration drives a schedule, SQL executes against virtual tables, and results flow to the database and logger.

```mermaid
sequenceDiagram
    participant Runner as "ConfigRefreshRunner"
    participant Config as "Config"
    participant Plugin as "ConfigPlugin"
    participant SQL as "SQLite Engine"
    participant Tables as "Virtual Table Plugins"
    participant DB as "Database Core"
    participant Logger as "Logger Plugin"

    Runner->>Config: refresh() on interval
    Config->>Plugin: genConfig
    Plugin-->>Config: source to JSON map
    Config->>Config: parse, validate, build schedule
    Config->>SQL: scheduled query text
    SQL->>Tables: invoke TablePlugin for referenced tables
    Tables-->>SQL: query_data rows
    SQL-->>Config: query results
    Config->>DB: persist results and query performance state
    Config->>Logger: log query results
```

Database access itself follows a registry-mediated request protocol, documented in [Database Core](../../reference/architecture/osquery-database/database_core_overview.md):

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

The database layer selects between the persistent `rocksdb` plugin and the deterministic, process-local `ephemeral` plugin (used for tests or when `disable_database` is set) — see [Ephemeral Storage](../../reference/architecture/osquery-database/ephemeral_storage_overview.md) for its ordered-map data model and scan/range semantics.

## Key Design Decisions

### Plugin And Registry Architecture

Nearly every extensible surface — configuration sources, loggers, distributed-query transport, and tables — is implemented as a registered plugin rather than a hard-coded module. This lets extension processes (`osquery/extensions`) add table, config, or logger plugins without modifying core code, and lets the database core route calls through the `database` registry so extensions never own a database instance directly.

### Database Abstraction With A Safe Fallback

`osquery/database/database.cpp` separates callers from the backing store through an `IDatabaseInterface` adapter. If the configured persistent plugin (`rocksdb`) fails setup, the registry automatically activates the `ephemeral` in-memory plugin and reports the failure — preventing a failed persistent backend from leaving the registry without any active implementation. Reset operations use reader/writer locking so normal reads/writes and a full reset cannot race.

### Configuration As A Change-Detected, Versioned Pipeline

Configuration is treated as untrusted, potentially remote input: content is comment-stripped, parsed with resource limits (maximum size and JSON nesting depth), hashed with SHA-1 per source to skip unchanged sources, and can be backed up to and restored from the database across refresh failures. Migrations (such as renaming `.audit.` event keys to `.auditeventpublisher.`) are versioned under `configurations/results_version` in the database so schema changes apply exactly once.

### SQLite As The Query Substrate

Rather than inventing a custom query language, osquery bridges SQLite's virtual table mechanism to `TablePlugin` implementations (`osquery/sql`). This gives the project full SQL (joins, filtering, aggregation) over live OS state without each table author re-implementing a query engine.

### Platform Adapters Over Platform Forks

Shared contracts (events, filesystem, tables) are defined once in portable code, with platform-specific implementations layered underneath (`osquery/events/linux`, `osquery/events/darwin`, `osquery/events/windows`; `osquery/core/windows`, `osquery/core/posix`). This keeps the event/publisher/subscriber model and the virtual-table contract identical across Linux, macOS, and Windows while isolating OS-specific APIs (procfs, ETW, EndpointSecurity, WMI) to their own modules.

### Generated, Vendored Dependency Headers Per Target

Third-party dependencies bundled under `libraries/cmake/source` (Augeas, Gflags, Glog, Libgcrypt, and others) ship as **generated, architecture-specific compatibility headers** (for example `libraries/cmake/source/gflags/generated/linux/x86_64/public/gflags/gflags.h` and the parallel Linux AArch64, macOS, and Windows variants). Each wrapper uses `include_next` to defer to the native system header first and only adds portability declarations, C++ aliases, or diagnostics when configuration requires them — native definitions are preserved wherever possible, and these files are marked as generated and must not be hand-edited; changes belong in the generation inputs, regenerated per target.

### CI-Integrated Dependency Vulnerability Scanning

`tools/ci/scripts/cve` scans third-party library manifests for known CVEs as part of continuous integration, using `nvdlib` and `pygit2` (declared in `tools/ci/scripts/cve/requirements.txt`). This keeps vendored-dependency risk visible without requiring every contributor to track upstream CVE feeds manually.

### Code Generation For Tables

`tools/codegen` generates table implementations and structured table API metadata from declarative table specifications, keeping the many virtual tables under `osquery/tables` consistent in shape (column typing, `TablePlugin` boilerplate) rather than hand-written per table.

## Where To Go Next

For deeper detail on any subsystem, consult the corresponding reference document:

- [Reference Architecture Overview](../../reference/architecture/README.md) — the full repository-wide reference, including every platform and library module.
- [Database Core Overview](../../reference/architecture/osquery-database/database_core_overview.md) and [Ephemeral Storage Overview](../../reference/architecture/osquery-database/ephemeral_storage_overview.md) — storage internals.
- [Ecosystem](../../reference/architecture/ecosystem.md) — the generated dependency/consumer graph for this repository.

For contribution workflow and local setup, see [Development](../README.md), [Environment Setup](../setup/environment.md), [Local Development](../setup/local-development.md), [Security](../security/README.md), [Testing](../testing/README.md), and [Contributing Guidelines](../contributing/guidelines.md).
