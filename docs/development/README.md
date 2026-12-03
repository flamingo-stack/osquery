at# Development

This section is the entry point for anyone contributing to the `flamingo-stack/osquery` codebase — a multi-language (C++, bash, Python) instrumentation framework providing an operating-system-level SQL query interface. It brings together environment setup, architecture notes, security guidance, testing practices, and contribution rules in one place.

> **Note on scope:** osquery is built as a native instrumentation daemon and toolset (osqueryd/osqueryi) composed of many focused modules — core process lifecycle, configuration, the SQL/virtual-table layer, the database abstraction, event publishers/subscribers, and a large set of platform-specific table implementations. There is no `package.json` or `pom.xml` in this repository; the build and dependency surface is defined through CMake and vendored third-party sources under `libraries/cmake/source`.

## Overview

Use this Development hub to find:

- **Environment setup** — what you need installed and how to bring up a local build.
- **Architecture references** — deep, component-level documentation generated from the codebase, covering the core daemon, the database layer, the SQL engine, event publishers, and the platform-specific table libraries.
- **Security practices** — how sensitive data, credentials, and platform permissions are handled in this codebase.
- **Testing** — how the test suites under components like `osquery/core/tests`, `osquery/config/tests`, and `osquery/carver/tests` are organized and run.
- **Contributing guidelines** — the conventions and review expectations for changes submitted to this repository.

Because osquery spans many platforms (Linux, macOS, Windows) and many independently documented components (augeas, gflags, glog, libaudit, rocksdb, sleuthkit, and dozens of table libraries), the architecture reference set is the largest part of this documentation. Start with the narrower setup and workflow docs first, then dive into the architecture references for the subsystem you are changing.

## Quick Navigation

| I want to... | Go to |
|---|---|
| Install prerequisites before building | [Prerequisites](../getting-started/prerequisites.md) |
| Get a working build running quickly | [Quick Start](../getting-started/quick-start.md) |
| Understand the project from scratch | [Introduction](../getting-started/introduction.md) |
| Walk through my first contribution | [First Steps](../getting-started/first-steps.md) |
| Configure my local environment | [Environment Setup](./setup/environment.md) |
| Run a full local development loop | [Local Development](./setup/local-development.md) |
| Understand the system architecture | [Architecture Overview](./architecture/README.md) |
| Review security practices | [Security](./security/README.md) |
| Run or write tests | [Testing](./testing/README.md) |
| Follow contribution conventions | [Contributing Guidelines](./contributing/guidelines.md) |

## How This Repository Fits Together

The repository graph currently shows `osquery` as a standalone node: it does not declare published artifacts that another repository in the organization's graph consumes, and it has no recorded upstream dependency on another internal repository. Index coverage for this relationship is **partial**, so an empty consumer list here is not proof that nothing depends on it elsewhere — it means the graph has not indexed such a relationship yet.

```mermaid
flowchart LR
    osquery["osquery"]
```

Internally, however, the codebase is organized as a rich set of cooperating native components. The [Architecture Overview](./architecture/README.md) is the hub for all of these, including:

- The core daemon lifecycle, SQL execution and table registry (see the osquery-core references).
- The database abstraction, which selects between a persistent `rocksdb`-backed plugin and an in-memory `ephemeral` plugin — documented in [Database Core Overview](../reference/architecture/osquery-database/database_core_overview.md) and [Ephemeral Storage Overview](../reference/architecture/osquery-database/ephemeral_storage_overview.md).
- Platform-specific event publishers and subscribers (Linux, macOS/Darwin, Windows).
- The large collection of platform table implementations (networking, system, applications) under their own reference pages.
- Vendored third-party libraries built via CMake (augeas, gflags, glog, libaudit, libgcrypt, libmagic, util-linux, and more), each with its own architecture page.

## Development Workflow At A Glance

```mermaid
flowchart TD
    A[Prerequisites] --> B[Environment Setup]
    B --> C[Local Development Build]
    C --> D[Write Code and Tests]
    D --> E[Run Tests]
    E --> F[Follow Contributing Guidelines]
    F --> G[Submit Changes]
```

1. Confirm your machine meets what is listed in [Prerequisites](../getting-started/prerequisites.md).
2. Follow [Environment Setup](./setup/environment.md) to configure your toolchain.
3. Use [Local Development](./setup/local-development.md) to build and iterate.
4. Consult the relevant [Architecture Overview](./architecture/README.md) page for the component you are touching before changing it — for example, the database layer documentation explains the `DatabasePlugin` registry and the `IDatabaseInterface` adapter implemented in `osquery/database/database.cpp`.
5. Review [Security](./security/README.md) guidance if your change touches credentials, encryption, or platform permissions (relevant native sources include files such as `openframe/openframe_encryption_service.cpp` and `openframe/openframe_token_extractor.cpp`).
6. Write or update tests following [Testing](./testing/README.md). The codebase keeps tests alongside the component they cover, for example `osquery/core/tests/`, `osquery/config/tests/`, and `osquery/carver/tests/carver_tests.cpp`.
7. Follow [Contributing Guidelines](./contributing/guidelines.md) before opening a change.

> Since this organization does not use GitHub Issues or GitHub Discussions, questions and coordination happen on the OpenMSP Slack community rather than on GitHub.

## Architecture Reference Index

The architecture documentation is organized by component. A representative sample relevant to day-to-day development:

| Area | Reference |
|---|---|
| Full architecture index | [Architecture Reference](../reference/architecture/README.md) |
| Repository ecosystem facts | [Ecosystem](../reference/architecture/ecosystem.md) |
| Core daemon | [osquery-core](../reference/architecture/osquery-core/osquery-core.md) |
| Core lifecycle | [Lifecycle](../reference/architecture/osquery-core/osquery-core/lifecycle/lifecycle.md) |
| SQL execution in core | [SQL Execution](../reference/architecture/osquery-core/osquery-core/sql_execution/sql_execution.md) |
| Supervision and logging | [Supervision And Logging](../reference/architecture/osquery-core/osquery-core/supervision-and-logging/supervision-and-logging.md) |
| Database abstraction | [Database Core](../reference/architecture/osquery-database/database_core.md) and [Database Core Overview](../reference/architecture/osquery-database/database_core_overview.md) |
| In-memory database fallback | [Ephemeral Storage](../reference/architecture/osquery-database/ephemeral_storage.md) and [Ephemeral Storage Overview](../reference/architecture/osquery-database/ephemeral_storage_overview.md) |
| Configuration | [osquery-config](../reference/architecture/osquery-config/osquery-config.md) |
| SQL engine | [osquery-sql](../reference/architecture/osquery-sql/osquery-sql.md) |
| SQLite execution | [SQLite Execution](../reference/architecture/osquery-sql/sqlite_execution/sqlite_execution.md) |
| Virtual table integration | [Virtual Table Integration](../reference/architecture/osquery-sql/virtual_table_integration/virtual_table_integration.md) |
| Distributed queries | [osquery-distributed](../reference/architecture/osquery-distributed/osquery-distributed.md) |
| Extensions | [osquery-extensions](../reference/architecture/osquery-extensions/osquery-extensions.md) |
| Filesystem utilities | [osquery-filesystem](../reference/architecture/osquery-filesystem/osquery-filesystem.md) |
| Hashing utilities | [osquery-hashing](../reference/architecture/osquery-hashing/osquery-hashing.md) |
| Linux events | [osquery-events-linux](../reference/architecture/osquery-events-linux/osquery-events-linux.md) |
| macOS/Darwin events | [osquery-events-darwin](../reference/architecture/osquery-events-darwin/osquery-events-darwin.md) |
| Windows events | [osquery-events-windows](../reference/architecture/osquery-events-windows/osquery-events-windows.md) |
| Experimental Linux events (BPF) | [osquery-experimental-linuxevents](../reference/architecture/osquery-experimental-linuxevents/osquery-experimental-linuxevents.md) |
| Numeric monitoring | [osquery-numeric-monitoring](../reference/architecture/osquery-numeric-monitoring/osquery-numeric-monitoring.md) |
| Dev tools | [osquery-devtools](../reference/architecture/osquery-devtools/osquery-devtools.md) |
| CI CVE scanning tooling | [tools-ci-cve](../reference/architecture/tools-ci-cve/tools-ci-cve.md) |
| Code generation tooling | [tools-codegen](../reference/architecture/tools-codegen/tools-codegen.md) |

<details>
<summary>More component references (networking, applications, system, and vendored libraries)</summary>

| Area | Reference |
|---|---|
| Networking tables (POSIX) | [osquery-tables-networking-posix](../reference/architecture/osquery-tables-networking-posix/osquery-tables-networking-posix.md) |
| Networking tables (Linux) | [osquery-tables-networking-linux](../reference/architecture/osquery-tables-networking-linux/osquery-tables-networking-linux.md) |
| Networking tables (Darwin) | [osquery-tables-networking-darwin](../reference/architecture/osquery-tables-networking-darwin/osquery-tables-networking-darwin.md) |
| Networking tables (Windows) | [osquery-tables-networking-windows](../reference/architecture/osquery-tables-networking-windows/osquery-tables-networking-windows.md) |
| Networking tables (curl) | [osquery-tables-networking-curl](../reference/architecture/osquery-tables-networking-curl/osquery-tables-networking-curl.md) |
| Application tables (Darwin) | [osquery-tables-applications-darwin](../reference/architecture/osquery-tables-applications-darwin/osquery-tables-applications-darwin.md) |
| Application tables (POSIX) | [osquery-tables-applications-posix](../reference/architecture/osquery-tables-applications-posix/osquery-tables-applications-posix.md) |
| Application tables (Chrome) | [osquery-tables-applications-chrome](../reference/architecture/osquery-tables-applications-chrome/osquery-tables-applications-chrome.md) |
| Application tables (JetBrains) | [osquery-tables-applications-jetbrains](../reference/architecture/osquery-tables-applications-jetbrains/osquery-tables-applications-jetbrains.md) |
| Application tables (VS Code) | [osquery-tables-applications-vscode](../reference/architecture/osquery-tables-applications-vscode/osquery-tables-applications-vscode.md) |
| Event tables (Darwin) | [osquery-tables-events-darwin](../reference/architecture/osquery-tables-events-darwin/osquery-tables-events-darwin.md) |
| Event tables (Linux) | [osquery-tables-events-linux](../reference/architecture/osquery-tables-events-linux/osquery-tables-events-linux.md) |
| Event tables (Windows) | [osquery-tables-events-windows](../reference/architecture/osquery-tables-events-windows/osquery-tables-events-windows.md) |
| System tables (Linux) | [osquery-tables-system-linux](../reference/architecture/osquery-tables-system-linux/osquery-tables-system-linux.md) |
| System tables (Darwin) | [osquery-tables-system-darwin](../reference/architecture/osquery-tables-system-darwin/osquery-tables-system-darwin.md) |
| System tables (Windows) | [osquery-tables-system-windows](../reference/architecture/osquery-tables-system-windows/osquery-tables-system-windows.md) |
| System tables (POSIX) | [osquery-tables-system-posix](../reference/architecture/osquery-tables-system-posix/osquery-tables-system-posix.md) |
| System tables (Python) | [osquery-tables-system-python](../reference/architecture/osquery-tables-system-python/osquery-tables-system-python.md) |
| System tables (EFI) | [osquery-tables-system-efi](../reference/architecture/osquery-tables-system-efi/osquery-tables-system-efi.md) |
| System tables (SMBIOS) | [osquery-tables-system-smbios](../reference/architecture/osquery-tables-system-smbios/osquery-tables-system-smbios.md) |
| System tables (hashing) | [osquery-tables-system-hash](../reference/architecture/osquery-tables-system-hash/osquery-tables-system-hash.md) |
| Utility tables | [osquery-tables-utility](../reference/architecture/osquery-tables-utility/osquery-tables-utility.md) |
| YARA tables | [osquery-tables-yara](../reference/architecture/osquery-tables-yara/osquery-tables-yara.md) |
| Core utilities — caches | [osquery-utils-caches](../reference/architecture/osquery-utils-caches/osquery-utils-caches.md) |
| Core utilities — conversions | [osquery-utils-conversions](../reference/architecture/osquery-utils-conversions/osquery-utils-conversions.md) |
| Core utilities — Linux dpkg | [osquery-utils-linux-dpkg](../reference/architecture/osquery-utils-linux-dpkg/osquery-utils-linux-dpkg.md) |
| Core utilities — system | [osquery-utils-system](../reference/architecture/osquery-utils-system/osquery-utils-system.md) |
| Core utilities — Windows | [osquery-utils-windows](../reference/architecture/osquery-utils-windows/osquery-utils-windows.md) |
| Worker IPC (POSIX) | [osquery-worker-ipc-posix](../reference/architecture/osquery-worker-ipc-posix/osquery-worker-ipc-posix.md) |
| Config plugin | [plugins-config](../reference/architecture/plugins-config/plugins-config.md) |
| Distributed plugin | [plugins-distributed](../reference/architecture/plugins-distributed/plugins-distributed.md) |
| Logger plugin | [plugins-logger](../reference/architecture/plugins-logger/plugins-logger.md) |
| Vendored: augeas (Linux/macOS, x86_64/aarch64) | [augeas-linux-x86_64](../reference/architecture/augeas-linux-x86_64/augeas-linux-x86_64.md), [augeas-linux-aarch64](../reference/architecture/augeas-linux-aarch64/augeas-linux-aarch64.md), [augeas-macos-x86_64](../reference/architecture/augeas-macos-x86_64/augeas-macos-x86_64.md), [augeas-macos-aarch64](../reference/architecture/augeas-macos-aarch64/augeas-macos-aarch64.md) |
| Vendored: gflags | [gflags](../reference/architecture/gflags/gflags.md) |
| Vendored: glog | [glog](../reference/architecture/glog/glog.md) |
| Vendored: libaudit | [libaudit](../reference/architecture/libaudit/libaudit.md) |
| Vendored: libgcrypt | [libgcrypt-x86_64](../reference/architecture/libgcrypt-x86_64/libgcrypt-x86_64.md), [libgcrypt-aarch64](../reference/architecture/libgcrypt-aarch64/libgcrypt-aarch64.md) |
| Vendored: libmagic | [libmagic](../reference/architecture/libmagic/libmagic.md) |
| Vendored: libdevmapper config | [libdevmapper-config](../reference/architecture/libdevmapper-config/libdevmapper-config.md) |
| Vendored: util-linux blkid | [util-linux-blkid-x86_64](../reference/architecture/util-linux-blkid-x86_64/util-linux-blkid-x86_64.md), [util-linux-blkid-aarch64](../reference/architecture/util-linux-blkid-aarch64/util-linux-blkid-aarch64.md) |
| Benchmarks | [osquery-main-benchmarks](../reference/architecture/osquery-main-benchmarks/osquery-main-benchmarks.md), [osquery-sql-benchmarks](../reference/architecture/osquery-sql-benchmarks/osquery-sql-benchmarks.md), [osquery-logger-benchmarks](../reference/architecture/osquery-logger-benchmarks/osquery-logger-benchmarks.md) |
| Remote enrollment/transport | [osquery-remote](../reference/architecture/osquery-remote/osquery-remote.md) |
| Process management (POSIX) | [osquery-process-posix](../reference/architecture/osquery-process-posix/osquery-process-posix.md) |
| Profiler (POSIX) | [osquery-profiler-posix](../reference/architecture/osquery-profiler-posix/osquery-profiler-posix.md) |
| Windows native API / WMI | [Native API](../reference/architecture/osquery-core-windows/native_api.md), [WMI Support](../reference/architecture/osquery-core-windows/wmi_support.md) |
| Windows users/groups | [osquery-system-usersgroups-windows](../reference/architecture/osquery-system-usersgroups-windows/osquery-system-usersgroups-windows.md) |

</details>

## Database Layer Highlight

Because the database abstraction underpins configuration, scheduled-query results, events, and carve state, it is worth understanding early. It is implemented in `osquery/database/database.cpp` and selects between a persistent `rocksdb`-backed plugin and an in-memory `ephemeral` plugin at startup, with storage domains for `configurations`, `queries`, `events`, `logs`, `carves`, `distributed`, `distributed_running`, and `query_performance`.

```mermaid
flowchart LR
    Caller["osquery Component"] --> Interface["IDatabaseInterface"]
    Interface --> Helpers["Database Helper Functions"]
    Helpers --> Registry["Database Registry"]
    Registry --> Plugin["Active DatabasePlugin"]
    Plugin --> Persistent["rocksdb Plugin"]
    Plugin --> Fallback["ephemeral Plugin"]
```

Key flags affecting local development and testing: `database_path` (and its alias `db_path`) select the on-disk store location, `disable_database` switches to the in-memory `ephemeral` plugin, and `database_dump` prints the contents of known domains. The `ephemeral` plugin, implemented in `osquery/database/ephemeral.cpp`, is the backend used by database-focused tests and by any run with `disable_database` enabled — see [Database Core Overview](../reference/architecture/osquery-database/database_core_overview.md) and [Ephemeral Storage Overview](../reference/architecture/osquery-database/ephemeral_storage_overview.md) for full detail, including the request protocol (`get`, `put`, `putBatch`, `remove`, `remove_range`, `scan`, `reset`) and the migration steps applied to the stored `results_version`.

## Where Tests Live

Tests are colocated with the components they exercise rather than kept in a single top-level test directory. Examples present in this repository include:

- `osquery/core/tests/` (including `tables_tests.cpp`, `query_tests.cpp`, `watcher_tests.cpp`, `process_tests.cpp`, `flags_tests.cpp`, and platform-specific tests such as `osquery/core/tests/windows/wmi_tests.cpp` and `osquery/core/tests/posix/permissions_tests.cpp`).
- `osquery/config/tests/` (`config_tests.cpp`, `packs.cpp`, `test_utils.cpp`).
- `osquery/carver/tests/carver_tests.cpp`.

The [Testing](./testing/README.md) document explains conventions for adding to these suites. The CI tooling under `tools/ci/scripts/cve` (which declares its Python dependencies in `tools/ci/scripts/cve/requirements.txt`, pinning `nvdlib` and `pygit2`) is covered in the [tools-ci-cve](../reference/architecture/tools-ci-cve/tools-ci-cve.md) reference rather than in the testing guide, since it performs third-party CVE scanning rather than product testing.

## Next Documents

Begin with [Prerequisites](../getting-started/prerequisites.md) if you have not set up a build environment yet, or jump straight to [Environment Setup](./setup/environment.md) and [Local Development](./setup/local-development.md) if your toolchain is ready. From there, the [Architecture Overview](./architecture/README.md) is the map for every subsystem referenced above.
