# osquery Repository Overview

## Purpose

`osquery` is a cross-platform system-observation engine. It exposes operating-system state through SQL tables, scheduled queries, event streams, configuration plugins, distributed queries, logging plugins, and extension processes.

The repository combines:

- A portable core for process lifecycle, configuration, SQL execution, storage, logging, scheduling, and plugins.
- Platform-specific implementations for Linux, macOS, Windows, and POSIX systems.
- Event publishers and subscribers for filesystem, process, network, audit, hardware, and system-log activity.
- Virtual tables for applications, networking, system state, users, packages, certificates, files, hashes, and other host data.
- Vendored and generated interfaces for libraries such as Augeas, Glog, Gflags, Libgcrypt, Libmagic, Blkid, and Libaudit.
- Development tools, code generators, benchmarks, and continuous-integration utilities.

The repository ecosystem snapshot records no upstream dependencies or downstream consumers for this repository. Because the snapshot has partial coverage, that absence does not prove that the project has no external integrations.

## Architecture Overview

The end-to-end runtime begins with process initialization and configuration loading. Configuration selects plugins, scheduled queries, event subscriptions, logging destinations, and runtime options. SQL statements are executed through SQLite-backed virtual tables, while event publishers deliver asynchronous operating-system activity to event subscribers. Results can be persisted, logged, returned through the shell, or transmitted through distributed-query and extension interfaces.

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

## Core Runtime Modules

### Osquery Core

[Osquery Core](https://github.com/flamingo-stack/osquery/tree/main/osquery/core) provides process lifecycle management, flags, initialization, shutdown coordination, logging contracts, scheduled-query result tracking, host identity, and worker supervision.

Its central interfaces connect the executable roles with registries, plugins, the database, the dispatcher, eventing, and platform adapters.

### Configuration

[Osquery Config](https://github.com/flamingo-stack/osquery/blob/main/osquery/config/config.cpp) loads and validates configuration supplied by configuration plugins. It interprets schedules, packs, parser-plugin input, watched files, query performance state, and configuration refreshes.

The built-in configuration implementations are documented in [Plugins Config](https://github.com/flamingo-stack/osquery/tree/main/plugins/config), including filesystem-backed configuration and configuration parser plugins.

### SQL And Virtual Tables

[Osquery SQL](https://github.com/flamingo-stack/osquery/tree/main/osquery/sql) provides the SQLite execution layer and bridges SQLite virtual tables to osquery `TablePlugin` implementations.

Detailed documentation is available through:

- [SQLite Execution](https://github.com/flamingo-stack/osquery/tree/main/osquery/sql/sqlite_execution)
- [Virtual Table Integration](https://github.com/flamingo-stack/osquery/tree/main/osquery/sql/virtual_table_integration)

The table implementations are organized under [`osquery/tables`](https://github.com/flamingo-stack/osquery/tree/main/osquery/tables), with platform-specific families for applications, events, networking, system state, utility data, and YARA integration.

### Database

[Osquery Database](https://github.com/flamingo-stack/osquery/tree/main/osquery/database) provides a storage abstraction for configuration state, scheduled-query data, event state, logs, carves, distributed-query metadata, and performance information.

Its documented submodules are:

- [Database Core](https://github.com/flamingo-stack/osquery/tree/main/osquery/database/database_core)
- [Ephemeral Storage](https://github.com/flamingo-stack/osquery/tree/main/osquery/database/ephemeral_storage)

The database facade allows callers to use registry-backed storage without depending directly on a particular persistence engine.

### Events

[Osquery Events](https://github.com/flamingo-stack/osquery/tree/main/osquery/events) defines the common publisher, subscriber, callback, event-factory, expiration, and event-storage contracts.

Platform implementations extend that model:

- [Linux Events](https://github.com/flamingo-stack/osquery/tree/main/osquery/events/linux) integrates audit, BPF, inotify, udev, and syslog sources.
- [Darwin Events](https://github.com/flamingo-stack/osquery/tree/main/osquery/events/darwin) integrates Disk Arbitration, EndpointSecurity, FSEvents, IOKit, OpenBSM, event taps, and reachability callbacks.
- [Windows Events](https://github.com/flamingo-stack/osquery/tree/main/osquery/events/windows) integrates ETW, NTFS USN Journal, and Windows Event Log sources.

### Extensions And Distributed Queries

[Osquery Extensions](https://github.com/flamingo-stack/osquery/tree/main/osquery/extensions) manages process-to-process extension communication, registry routing, extension discovery, SQL delegation, health monitoring, and lifecycle control.

[Osquery Distributed](https://github.com/flamingo-stack/osquery/blob/main/osquery/distributed/distributed.h) defines request and result contracts for remote SQL work. The [Plugins Distributed](https://github.com/flamingo-stack/osquery/tree/main/plugins/distributed) module supplies the TLS-backed transport adapter.

### Filesystem And Platform Adapters

[Osquery Filesystem](https://github.com/flamingo-stack/osquery/tree/main/osquery/filesystem) provides portable file operations, directory traversal, path matching, metadata access, and platform-specific implementations. Linux-specific readers also support procfs, mounts, descriptors, namespaces, sockets, and memory inspection.

Platform table modules consume these shared abstractions alongside native operating-system APIs such as procfs, sysfs, netlink, WMI, Windows Registry, Core Foundation, Mach, IOKit, and POSIX interfaces.

## Repository Structure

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

## Development And Supporting Components

- [`plugins/logger`](https://github.com/flamingo-stack/osquery/tree/main/plugins/logger) provides filesystem-backed query and status logging.
- [`tools/codegen`](https://github.com/flamingo-stack/osquery/tree/main/tools/codegen) generates table implementations and structured table API metadata from table specifications.
- [`tools/ci/scripts/cve`](https://github.com/flamingo-stack/osquery/tree/main/tools/ci/scripts/cve) scans third-party library manifests for known vulnerabilities.
- Benchmark modules under [`osquery/*/benchmarks`](https://github.com/flamingo-stack/osquery/tree/main/osquery) measure logger, SQL, and runtime behavior.
- Generated library interfaces under [`libraries/cmake/source`](https://github.com/flamingo-stack/osquery/tree/main/libraries/cmake/source) provide target-specific C and C++ compatibility boundaries.