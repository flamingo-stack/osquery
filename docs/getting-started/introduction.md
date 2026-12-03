
# Introduction

## What Is This Project

`osquery` is a cross-platform system-observation engine that exposes operating-system state through SQL. Instead of writing bespoke scripts to inspect processes, files, network state, installed packages, or application configuration, you write a SQL query and `osquery` answers it against virtual tables backed by live operating-system data.

This repository, `flamingo-stack/osquery`, is the Flamingo Stack fork of `osquery`. It combines:

- A portable core for process lifecycle, configuration, SQL execution, storage, logging, scheduling, and plugins.
- Platform-specific implementations for Linux, macOS, Windows, and POSIX systems.
- Event publishers and subscribers for filesystem, process, network, audit, hardware, and system-log activity.
- Virtual tables for applications, networking, system state, users, packages, certificates, files, hashes, and other host data.
- Vendored and generated interfaces for libraries such as Augeas, Glog, Gflags, Libgcrypt, Libmagic, Blkid, and Libaudit, under `libraries/cmake/source/`.
- Development tools, code generators, benchmarks, and continuous-integration utilities under `tools/`.
- OpenFrame-specific integration code under `openframe/`, including `openframe/openframe_authorization_manager.cpp`, `openframe/openframe_encryption_service.cpp`, `openframe/openframe_machine_id_provider.cpp`, and `openframe/openframe_token_refresher.cpp`.

`osquery` turns a running host into a relational database: scheduled SQL queries run against system tables and the results can be logged, streamed, or queried interactively through the built-in shell.

## Flamingo And OpenFrame Context

[Flamingo](https://flamingo.run) is an AI-powered MSP (Managed Service Provider) platform that replaces expensive proprietary software with open-source alternatives enhanced by intelligent automation. [OpenFrame](https://openframe.ai) ([flamingo.run/openframe](https://www.flamingo.run/openframe)) is Flamingo's unified platform that integrates multiple MSP tools, including endpoint visibility, into a single AI-driven interface.

Within that ecosystem, this `osquery` fork supplies the endpoint-telemetry layer: the SQL-queryable visibility into running hosts that OpenFrame's automation and reporting layers build on. The repository adds OpenFrame-specific glue — authorization, encryption, machine identity, and token handling — on top of upstream `osquery`'s table and event infrastructure, located under `osquery/main/main.cpp` (entry point) and `openframe/`.

> According to the repository's ecosystem graph, this repository currently publishes no artifact pinned by another repository in the graph, and no consumer is recorded for it. Coverage is partial, so this does not prove the project has no external integrations; it means the graph snapshot does not currently see one.

## Key Features And Benefits

| Area | What It Gives You |
|---|---|
| SQL-based inventory | Query processes, users, packages, network interfaces, and more as if they were database tables (see `osquery/tables/`). |
| Scheduled queries and packs | Configuration-driven recurring queries managed through `osquery/config/config.cpp` and `osquery/config/packs.cpp`. |
| Event-driven monitoring | Publishers and subscribers for filesystem, process, audit, and hardware events per platform (`osquery/events/linux`, `osquery/events/darwin`, `osquery/events/windows`). |
| Pluggable storage | A database abstraction (`osquery/database/database.cpp`) that selects a persistent `rocksdb` backend or an in-memory `ephemeral` fallback. |
| Extensibility | A plugin and extension model so new tables, loggers, and config sources can be added out-of-process (`osquery/extensions/`, `external/examples/`). |
| Distributed queries | A remote query/result contract (`osquery/distributed/distributed.h`) with a TLS-backed transport plugin. |
| Interactive shell and profiling | The `osqueryd`/shell entry point in `osquery/main/main.cpp` supports interactive queries, profiling mode, and service install/uninstall. |
| OpenFrame integration | Machine identity, token, and encryption services under `openframe/` that connect host telemetry to the OpenFrame platform. |

Because results are plain SQL rows, the same query logic works whether you are doing ad hoc investigation in the shell, scheduling recurring compliance checks, or streaming results into a SIEM through a logger plugin.

## Target Audience

This repository is relevant to:

- **Security and IT teams** who need host-level visibility (processes, users, network state, installed software) across fleets of Linux, macOS, and Windows machines.
- **MSP technicians and engineers** using OpenFrame, who rely on `osquery`-collected data as part of Flamingo's AI-driven automation.
- **Platform and backend engineers** building or extending OpenFrame's device-telemetry pipeline, including the authorization, encryption, and token-handling code under `openframe/`.
- **Contributors to `osquery` itself** who want to add virtual tables, event publishers, or logger/config plugins, or who maintain the vendored library layer under `libraries/cmake/source/`.

## Quick Overview

The diagram below summarizes how a query moves through the system, from process startup and configuration to SQL execution against virtual tables and event-backed data, and finally to results delivery.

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

The entry point that wires this together for the daemon and interactive shell is `osquery/main/main.cpp`, which initializes the registry, configuration, and database before starting either the scheduler (`startDaemon`) or the interactive shell (`startShell`).

## Where To Go Next

The rest of the getting-started section walks through installing prerequisites, running your first query, and setting up a development environment:

- [Prerequisites](./prerequisites.md) — hardware and software you need before building or running this repository.
- [Quick Start](./quick-start.md) — the fastest path to a running `osquery` instance.
- [First Steps](./first-steps.md) — what to try once `osquery` is running.

For deeper technical material:

- [Development Overview](../development/README.md) — how the codebase is organized for contributors.
- [Development Environment Setup](../development/setup/environment.md) and [Local Development](../development/setup/local-development.md) — setting up a build and edit loop.
- [Architecture Overview](../development/architecture/README.md) and the detailed [Reference Architecture](../reference/architecture/README.md) — how core runtime modules (configuration, SQL, database, events, extensions) fit together, including the [Database Core](../reference/architecture/osquery-database/database_core_overview.md) and [Ephemeral Storage](../reference/architecture/osquery-database/ephemeral_storage_overview.md) subsystems.
- [Testing](../development/testing/README.md), [Security](../development/security/README.md), and [Contributing Guidelines](../development/contributing/guidelines.md) — how to validate changes and submit them.

## Hardware Requirements

Building and running this repository comfortably requires:

| Tier | RAM | CPU Cores | Disk |
|---|---|---|---|
| Minimum | 24 GB | 6 | 50 GB |
| Recommended | 32 GB | 12 | 100 GB |

See [Prerequisites](./prerequisites.md) for the full list of required tooling.

## Community

This project does not use GitHub Issues or GitHub Discussions for support or coordination. Community discussion, questions, and support happen on the OpenMSP Slack community: [openmsp.ai](https://www.openmsp.ai/) (join via the [Slack invite link](https://join.slack.com/t/openmsp/shared_invite/zt-36bl7mx0h-3~U2nFH6nqHqoTPXMaHEHA)).

## License

This repository carries two license files with different scopes:

- `LICENSE` governs the core `osquery` codebase: contributions are licensed under both [LICENSE-Apache-2.0](https://github.com/flamingo-stack/osquery/blob/main/LICENSE-Apache-2.0) and [LICENSE-GPL-2.0](https://github.com/flamingo-stack/osquery/blob/main/LICENSE-GPL-2.0), and users of `osquery` may choose either. Its SPDX identifier is `Apache-2.0 OR GPL-2.0-only`, and this dual-license notice appears throughout individual source files (for example, the header comments in `osquery/main/main.cpp` and `osquery/main/main.h`).
- `LICENSE.md` defines **The Flamingo AI Unified License v1.0**, which governs Flamingo AI's own contributions across its products (including OpenFrame). Its appendix explicitly lists `osquery` as an upstream component that remains dual-licensed under Apache-2.0 OR GPL-2.0-only, separate from Flamingo AI's own contributed code.

In short: the upstream `osquery` engine in this repository remains under `Apache-2.0 OR GPL-2.0-only`, while any Flamingo AI-authored additions (such as the `openframe/` integration code) fall under The Flamingo AI Unified License v1.0 as described in `LICENSE.md`.
