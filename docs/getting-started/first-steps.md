# First Steps

This page walks through what to do right after you have built or installed `osquery` from this repository (`flamingo-stack/osquery`), how to configure it for first use, which parts of the system are worth exploring first, and where to get help if something does not work as expected.

If you have not yet installed osquery, start with [Introduction](./introduction.md), [Prerequisites](./prerequisites.md), and [Quick Start](./quick-start.md) before coming back here.

> **Note on hardware.** osquery itself is a lightweight agent, but if you are building the full OpenFrame/Flamingo stack around it (database, UI, orchestration), plan for the documented minimums: 24GB RAM, 6 CPU cores, and 50GB disk, with 32GB RAM, 12 CPU cores, and 100GB disk recommended for comfortable day-to-day development.

## What You Just Installed

osquery is a cross-platform system-observation engine. It exposes operating-system state as SQL tables, lets you run ad-hoc or scheduled queries against that state, reacts to OS events in near real time, and can log, distribute, or extend all of that behavior through plugins. The repository ecosystem snapshot for `osquery` records no upstream dependencies it consumes from other repositories in this organization and no downstream consumers that pin it, and that snapshot has only partial coverage, so the absence of a listed consumer does not prove nothing else in the organization uses it.

```mermaid
flowchart LR
    r_osquery["osquery"]
```

At runtime, the pieces fit together like this:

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

Two binaries matter most while you get oriented:

- `osqueryi`, the interactive shell, which launches directly into the SQL shell (`osquery::launchIntoShell`) when you run it without arguments or with a query on the command line.
- `osqueryd`, the daemon, which loads configuration, starts the scheduler, and optionally starts the distributed query service (`startDistributed`) before entering its run loop.

Both entry points share the same startup logic in [`osquery/main/main.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/main/main.cpp): flags are parsed, the registry and plugins are initialized through `Initializer`, and then the process decides whether it is a daemon, a shell, or a worker spawned by the watchdog.

## First 5 Things To Do After Installation

### 1. Confirm the shell starts and can query basic tables

Launch the interactive shell and run a simple query against a core table to confirm the binary, SQLite engine, and virtual table registry are wired up correctly:

```bash
osqueryi "SELECT pid, name, path FROM processes LIMIT 5;"
```

If this returns rows, the SQL engine, table registry, and platform adapters described in [Osquery SQL](../reference/architecture/osquery-sql/osquery-sql.md) and [Osquery Core](../reference/architecture/osquery-core/osquery-core.md) are functioning.

### 2. Decide on a configuration plugin and create a configuration file

osquery needs an active `config` plugin before it can schedule anything. The built-in default is the `filesystem` plugin (`FilesystemConfigPlugin`), documented in [Plugins Config](../reference/architecture/plugins-config/plugins-config.md). It reads a primary JSON file named by the `config_path` flag (default `osquery.conf` under `OSQUERY_HOME`), plus any `config_path.d/*.conf` fragments, sorted and applied before the primary file. Create a minimal configuration containing a `schedule` and, optionally, an `options` section, then validate it:

```bash
osqueryd --config_path /path/to/osquery.conf --config_check
```

`config_check` validates configuration and exits without starting the refresh service, which is the fastest way to catch a malformed file before running the daemon for real.

### 3. Choose where logs and query results go

Decide on a logger plugin before your first scheduled run. The filesystem-backed logger is documented in [Plugins Logger](../reference/architecture/plugins-logger/plugins-logger.md). Logger configuration is applied even when the broader registry reconfiguration path runs separately, so each active logger receives its own `configure()` call on every configuration refresh.

### 4. Decide on persistent vs. ephemeral storage

osquery's [Database Core](../reference/architecture/osquery-database/database_core_overview.md) selects `rocksdb`-backed persistent storage by default and retries plugin activation up to 25 times with a 200-millisecond delay during initialization. If you want a disposable, in-memory backend instead (useful for a quick trial, a container smoke test, or scripted testing), pass `--disable_database` to activate the built-in [Ephemeral Storage](../reference/architecture/osquery-database/ephemeral_storage_overview.md) plugin. Remember that ephemeral storage discards all state on `setUp`/reset and is not meant for production use.

### 5. Run the daemon once and verify the schedule executes

Start `osqueryd` pointed at your configuration and confirm scheduled queries run and log output appears where you expect:

```bash
osqueryd --config_path /path/to/osquery.conf --database_path /path/to/osquery.db
```

Watch for the daemon reaching its normal run loop (`startDaemon` calls `startScheduler()` after an optional distributed-query service start). If a scheduled query repeatedly triggers resource limits, osquery will temporarily denylist it for 24 hours rather than let it degrade the host, so an absent result for one query is sometimes expected behavior, not a bug.

## Common Initial Configuration

### Core Flags You Will Touch First

| Flag | Purpose |
| --- | --- |
| `config_plugin` | Selects the active configuration plugin; defaults to `filesystem`. |
| `config_path` | Path to the primary configuration JSON file consumed by the filesystem plugin. |
| `config_check` | Validates configuration and exits instead of starting the refresh service. |
| `config_dump` | Prints returned configuration content and requests shutdown; useful for inspecting what a plugin resolves. |
| `config_refresh` | Normal refresh interval in seconds; `0` disables periodic refresh. |
| `config_accelerated_refresh` | Retry interval, in seconds, used after a failed refresh (defaults to 300). |
| `config_enable_backup` | Enables database-backed configuration backup so a failed first refresh can restore the last-known-good sources. |
| `database_path` / `db_path` | Controls the on-disk location for the persistent `rocksdb` database. |
| `disable_database` | Activates the in-memory `ephemeral` database plugin instead of `rocksdb`. |
| `disable_events` | Turns off event publishers/subscribers; the shell sets this automatically for one-shot queries. |
| `disable_extensions` | Disables the extension manager; useful when you are not loading any extension processes. |

These are drawn directly from the configuration lifecycle implemented in [`osquery/config/config.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/config/config.cpp) and described in [Osquery Config](../reference/architecture/osquery-config/osquery-config.md).

### Shaping The `schedule` And `packs` Sections

The `schedule` object in your configuration becomes the special `main` pack. The `packs` object accepts either an inline pack definition or a string resource name that the active configuration plugin resolves through its `genPack` action — the filesystem plugin treats a pack value of `*` as a glob pattern and loads every matching file as a separately named pack. Keep this in mind if you start splitting configuration across multiple files.

### Configuration Parser Plugins Worth Knowing About

Several built-in parser plugins interpret specific top-level configuration keys, and you will likely touch more than one as you configure a real deployment:

- `options` — converts a JSON `options` object into runtime flag values; it is always applied first so other parsers can depend on flags it sets.
- `decorators` — attaches SQL-derived columns to logs and results on `load`, `always`, or `interval` triggers.
- `file_paths` / `exclude_paths` / `file_accesses` — registers path patterns and categories consumed by file-event monitoring.
- `views` — creates, updates, and persists named SQL views backed by the query database.
- `events` — preserves the `events` object for the event subsystem to consume later in the lifecycle.

All of these are documented together in [Plugins Config](../reference/architecture/plugins-config/plugins-config.md).

### Fragmenting Configuration

If you prefer not to maintain one large file, drop additional `*.conf` fragments into a `config_path.d/` directory next to your primary configuration file. Fragments are discovered, sorted lexicographically, and applied before the primary file, so naming fragments with a numeric prefix gives you predictable precedence.

## Exploring Key Features

### Querying System State With Virtual Tables

The largest part of osquery's surface area is its table catalog. Tables are grouped by platform and domain under `osquery/tables`, and the architecture that bridges SQLite to osquery's `TablePlugin` implementations is documented in [Osquery SQL](../reference/architecture/osquery-sql/osquery-sql.md), with deeper detail in [SQLite Execution](../reference/architecture/osquery-sql/sqlite_execution/sqlite_execution.md) and [Virtual Table Integration](../reference/architecture/osquery-sql/virtual_table_integration/virtual_table_integration.md). Start by exploring a few platform-relevant families:

- Networking: [Osquery Tables Networking Posix](../reference/architecture/osquery-tables-networking-posix/osquery-tables-networking-posix.md), [Osquery Tables Networking Darwin](../reference/architecture/osquery-tables-networking-darwin/osquery-tables-networking-darwin.md), [Osquery Tables Networking Linux](../reference/architecture/osquery-tables-networking-linux/osquery-tables-networking-linux.md), [Osquery Tables Networking Windows](../reference/architecture/osquery-tables-networking-windows/osquery-tables-networking-windows.md).
- Applications: [Osquery Tables Applications Darwin](../reference/architecture/osquery-tables-applications-darwin/osquery-tables-applications-darwin.md), [Osquery Tables Applications Chrome](../reference/architecture/osquery-tables-applications-chrome/osquery-tables-applications-chrome.md), [Osquery Tables Applications Vscode](../reference/architecture/osquery-tables-applications-vscode/osquery-tables-applications-vscode.md), [Osquery Tables Applications Jetbrains](../reference/architecture/osquery-tables-applications-jetbrains/osquery-tables-applications-jetbrains.md).
- System state: [Osquery Tables System Linux](../reference/architecture/osquery-tables-system-linux/osquery-tables-system-linux.md), [Osquery Tables System Windows](../reference/architecture/osquery-tables-system-windows/osquery-tables-system-windows.md), [Osquery Tables System Darwin](../reference/architecture/osquery-tables-system-darwin/osquery-tables-system-darwin.md).
- Utility tables used across platforms: [Osquery Tables Utility](../reference/architecture/osquery-tables-utility/osquery-tables-utility.md), including [File Table](../reference/architecture/osquery-tables-utility/file_table.md) and [Time Table](../reference/architecture/osquery-tables-utility/time_table.md).

A concrete, well-documented example worth running once your shell is working is the Darwin routing and ARP cache tables, which read kernel route messages through `sysctl` and expose both `routes` and ARP data; see [Routes Arp](../reference/architecture/osquery-tables-networking-darwin/routes_arp.md) for how that pipeline works end to end.

### Watching Events As They Happen

Instead of polling, osquery can subscribe to OS-level event sources and expose them as queryable event tables. The shared publisher/subscriber contracts live in [Osquery Events](../reference/architecture/osquery-events/osquery-events.md), with platform-specific integrations in:

- [Osquery Events Linux](../reference/architecture/osquery-events-linux/osquery-events-linux.md) (audit, BPF, inotify, udev, syslog)
- [Osquery Events Darwin](../reference/architecture/osquery-events-darwin/osquery-events-darwin.md) (Disk Arbitration, EndpointSecurity, FSEvents, IOKit, OpenBSM)
- [Osquery Events Windows](../reference/architecture/osquery-events-windows/osquery-events-windows.md), including [ETW](../reference/architecture/osquery-events-windows/etw.md), [NTFS](../reference/architecture/osquery-events-windows/ntfs.md), and [Event Log](../reference/architecture/osquery-events-windows/event_log.md)

Event-backed tables for querying those streams are documented separately: [Osquery Tables Events Linux](../reference/architecture/osquery-tables-events-linux/osquery-tables-events-linux.md), [Osquery Tables Events Darwin](../reference/architecture/osquery-tables-events-darwin/osquery-tables-events-darwin.md), and [Osquery Tables Events Windows](../reference/architecture/osquery-tables-events-windows/osquery-tables-events-windows.md). An experimental Linux-only path worth trying if you are on a recent kernel is BPF-based process monitoring, covered in [Osquery Experimental Linuxevents](../reference/architecture/osquery-experimental-linuxevents/osquery-experimental-linuxevents.md) and its [Bpf Process Events Table](../reference/architecture/osquery-experimental-linuxevents/osquery-experimental-linuxevents/bpf_process_events_table/bpf_process_events_table.md).

### Scheduling Recurring Queries With Packs

Once ad-hoc queries feel natural, move recurring checks into the `schedule` or into named packs, as described above. [Osquery Config](../reference/architecture/osquery-config/osquery-config.md) explains how packs evaluate platform and version compatibility, optional sharding, and discovery queries before `Pack::shouldPackExecute()` allows a pack to run — useful background when a pack you expect to run silently does not.

### Trying Distributed Queries And Extensions

If your deployment needs to push ad-hoc queries to fleets of hosts rather than only running local schedules, read [Osquery Distributed](../reference/architecture/osquery-distributed/osquery-distributed.md) for the request/result contracts and [Plugins Distributed](../reference/architecture/plugins-distributed/plugins-distributed.md) for the TLS-backed transport adapter. `startDaemon` in `main.cpp` starts the distributed service conditionally and logs a message rather than failing hard when it is not configured, so an unconfigured distributed service is expected in a local setup.

For extending osquery itself with custom tables, config plugins, or logger plugins without modifying this repository, look at the example extension processes under `external/examples`: [`external/examples/config_plugin/main.cpp`](https://github.com/flamingo-stack/osquery/blob/main/external/examples/config_plugin/main.cpp) shows a minimal `ConfigPlugin`, and [`external/examples/read_only_table/main.cpp`](https://github.com/flamingo-stack/osquery/blob/main/external/examples/read_only_table/main.cpp) shows a minimal `TablePlugin`. Both register themselves with `REGISTER_EXTERNAL` and connect through `startExtension`, which is the pattern described more fully in [Osquery Extensions](../reference/architecture/osquery-extensions/osquery-extensions.md).

### Inspecting The Database Layer Directly

If you need to understand what osquery has persisted — scheduled-query performance history, carve metadata, distributed-query state — the `database_dump` flag prints known-domain contents, and the storage domains themselves (`configurations`, `queries`, `events`, `logs`, `carves`, `distributed`, `distributed_running`, `query_performance`) are described in [Database Core](../reference/architecture/osquery-database/database_core.md).

## Where To Get Help

This project does not use GitHub Issues or GitHub Discussions for support. Instead:

- Join the **OpenMSP Slack community** at [openmsp.ai](https://www.openmsp.ai/) (invite link: `https://join.slack.com/t/openmsp/shared_invite/zt-36bl7mx0h-3~U2nFH6nqHqoTPXMaHEHA`) to ask questions, report problems, and discuss configuration with other users and maintainers.
- Learn more about the broader platform this repository supports at [flamingo.run](https://flamingo.run) and [openframe.ai](https://openframe.ai).
- For anything specific to contributing code, review [Contributing Guidelines](../development/contributing/guidelines.md), the [Development Overview](../development/README.md), and the [Testing Guide](../development/testing/README.md) before opening a pull request against [flamingo-stack/osquery](https://github.com/flamingo-stack/osquery).

If you believe you have found a security-relevant issue, read [Security](../development/security/README.md) before posting details anywhere public.

## Continuing From Here

Once the five steps above are complete, the natural next steps are:

- Set up a proper local build and development loop by following [Environment Setup](../development/setup/environment.md) and [Local Development](../development/setup/local-development.md).
- Read [Architecture Overview](../development/architecture/README.md) and the deeper [Reference Architecture](../reference/architecture/README.md) to understand how configuration, SQL execution, events, and the database layer fit together before you start modifying table implementations or adding plugins.
- If you plan to touch vendored, generated dependency code (Augeas, Glog, Gflags, Libgcrypt, Libmagic, and similar libraries under `libraries/cmake/source`), read the corresponding reference pages — for example [Augeas Gnulib Linux Aarch64](../reference/architecture/augeas-gnulib-linux-aarch64/augeas-gnulib-linux-aarch64.md) — before editing anything there, since those headers are machine-generated and marked `DO NOT EDIT`.
