
<div align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://shdrojejslhgnojzkzak.supabase.co/storage/v1/object/public/public/doc-orchestrator/logos/1771371901777-lc3cse-logo-openframe-full-dark-bg.png">
    <source media="(prefers-color-scheme: light)" srcset="https://shdrojejslhgnojzkzak.supabase.co/storage/v1/object/public/public/doc-orchestrator/logos/1771372526604-k3y1w-logo-openframe-full-light-bg.png">
    <img alt="OpenFrame" src="https://shdrojejslhgnojzkzak.supabase.co/storage/v1/object/public/public/doc-orchestrator/logos/1771372526604-k3y1w-logo-openframe-full-light-bg.png" width="400">
  </picture>
</div>

<p align="center">
  <a href="LICENSE.md"><img alt="License" src="https://img.shields.io/badge/LICENSE-FLAMINGO%20AI%20Unified%20v1.0-%23FFC109?style=for-the-badge&labelColor=white"></a>
</p>

# osquery

`osquery` is a cross-platform system-observation engine that exposes operating-system state through SQL. Instead of writing bespoke scripts to inspect processes, files, network state, installed packages, or application configuration, you write a SQL query and `osquery` answers it against virtual tables backed by live operating-system data.

This repository, `flamingo-stack/osquery`, is the Flamingo Stack fork of `osquery`. Within the [Flamingo](https://flamingo.run) / [OpenFrame](https://openframe.ai) ([flamingo.run/openframe](https://www.flamingo.run/openframe)) ecosystem, this fork supplies the endpoint-telemetry layer: the SQL-queryable visibility into running hosts that OpenFrame's automation and reporting layers build on. It adds OpenFrame-specific glue — authorization, encryption, machine identity, and token handling — under `openframe/`, on top of upstream `osquery`'s table and event infrastructure.

> According to the repository's ecosystem graph, this repository currently publishes no artifact pinned by another repository in the graph, and no consumer is recorded for it. Coverage is partial, so this does not prove the project has no external integrations; it means the graph snapshot does not currently see one.

## Features

- **SQL-based host inventory** — query processes, users, packages, network interfaces, and more as if they were database tables, under `osquery/tables/`.
- **Scheduled queries and packs** — configuration-driven recurring queries managed through `osquery/config/config.cpp` and `osquery/config/packs.cpp`.
- **Event-driven monitoring** — publishers and subscribers for filesystem, process, audit, and hardware events per platform (`osquery/events/linux`, `osquery/events/darwin`, `osquery/events/windows`).
- **Pluggable storage** — a database abstraction (`osquery/database/database.cpp`) that selects a persistent `rocksdb` backend or an in-memory `ephemeral` fallback.
- **Extensibility** — a plugin and extension model so new tables, loggers, and config sources can be added out-of-process (`osquery/extensions/`, `external/examples/`).
- **Distributed queries** — a remote query/result contract (`osquery/distributed/distributed.h`) with a TLS-backed transport plugin.
- **Interactive shell and profiling** — the `osqueryd`/shell entry point in `osquery/main/main.cpp` supports interactive queries, profiling mode, and service install/uninstall.
- **OpenFrame integration** — machine identity, token, and encryption services under `openframe/` that connect host telemetry to the OpenFrame platform.

## Technology Stack

`osquery` is a native C++ (cpp), Python, and shell (bash) codebase built with CMake — there is no package.json or pom.xml in this repository. The build compiles osquery's own sources alongside a large tree of vendored, generated third-party libraries under `libraries/cmake/source/`, including Augeas, Glog, Gflags, Libgcrypt, Libmagic, Blkid, and Libaudit, across Linux, macOS, and Windows targets (`x86_64` and `aarch64`).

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

The repository's own ecosystem graph currently records no upstream dependency manifests pinned by other repositories and no downstream consumers pinned to a published artifact from this repository. Coverage is partial, so this reflects the graph snapshot rather than a guarantee that no integration exists.

## Quick Start

### Prerequisites

Building this repository comfortably requires a 64-bit Linux, macOS, or Windows machine with a C++ toolchain capable of building the vendored third-party libraries under `libraries/cmake/source/`.

| Tier | RAM | CPU Cores | Disk |
|---|---|---|---|
| Minimum | 24 GB | 6 | 50 GB |
| Recommended | 32 GB | 12 | 100 GB |

See [Prerequisites](./docs/getting-started/prerequisites.md) for the full tooling list, including CMake, a C/C++ toolchain, Docker with `buildx`, and Python 3.

### Clone the Repository

```bash
git clone https://github.com/flamingo-stack/osquery.git
cd osquery
```

### Inspect the Entry Points

The two executables this repository produces are defined in `osquery/main/`:

- `osquery/main/main.cpp` implements `startOsquery(int argc, char* argv[])`, the shared entry point for both the interactive shell and the daemon.
- `osquery/main/main.h` declares `startOsquery`, plus the platform service-install hooks `installService` and `uninstallService` used on Windows.

`startOsquery` decides, at runtime, whether the process becomes `osqueryi` (the interactive SQL shell, via `startShell`) or `osqueryd` (the background daemon, via `startDaemon`, which starts the distributed query service and the scheduler run-loop).

### Run the Repository's Own Checks

A copyright-header check script, runnable without a full build, is a fast way to confirm your checkout is sane:

```bash
python3 tools/ci/scripts/check_copyright_headers.py
```

### Try a Query

Once you have a built `osqueryi` binary:

```bash
osqueryi "SELECT pid, name, path FROM processes LIMIT 5;"
```

For the complete walkthrough — including the toolchain Docker image, the smallest example extension table, and querying the database core directly in ephemeral mode — see [Quick Start](./docs/getting-started/quick-start.md) and [First Steps](./docs/getting-started/first-steps.md).

### Windows

A prebuilt CLI download is available for Windows AMD64:

```text
https://github.com/flamingo-stack/openframe-cli/releases/latest/download/openframe-cli_windows_amd64.zip
```

Run the installer the same way as on other operating systems.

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

## Documentation

📚 See the [Documentation](./docs/README.md) for comprehensive guides, including the full [Reference Architecture](./docs/reference/architecture/README.md), [Development Overview](./docs/development/README.md), and [Getting Started](./docs/getting-started/introduction.md) tutorials.

## Community

This project does not use GitHub Issues or GitHub Discussions for support or coordination. Community discussion, questions, and support happen on the OpenMSP Slack community: [openmsp.ai](https://www.openmsp.ai/) (join via the [Slack invite link](https://join.slack.com/t/openmsp/shared_invite/zt-36bl7mx0h-3~U2nFH6nqHqoTPXMaHEHA)).

---
<div align="center">
  Built with 💛 by the <a href="https://www.flamingo.run/about"><b>flamingo</b></a> team
</div>
