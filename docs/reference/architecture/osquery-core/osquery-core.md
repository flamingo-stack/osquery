# Osquery Core

The Osquery Core module provides the process lifecycle, configuration flags, SQL table execution, scheduled-query result tracking, logging contracts, shutdown coordination, host identity, and worker supervision used by the osquery daemon, shell, tests, and extensions.

The module is an execution foundation rather than a single service. It coordinates other subsystems through registries, plugins, the database, the dispatcher, the event factory, and platform adapters. Its public data structures are intentionally small and serializable so that query results, constraints, status logs, and performance data can cross subsystem and extension boundaries.

## Responsibilities

- Parse and expose osquery-specific command-line and configuration flags.
- Initialize daemon, shell, worker, watcher, extension, database, logger, and eventing state.
- Provide a cooperative shutdown request and a bounded forced-shutdown path.
- Attach SQLite virtual tables and pass predicates, selected columns, and cache state to table implementations.
- Persist scheduled-query history, calculate added and removed rows, and serialize query log records.
- Expose logger contracts for result data, status lines, snapshots, and events.
- Identify hosts using hostnames, hardware or instance UUIDs, ephemeral identifiers, or an explicitly configured value.
- Monitor workers and extensions for CPU, memory, restart, and process-parent violations.

## Architecture Overview

The startup path is centered on `Initializer`. It selects the executable role, parses flags, initializes registries and plugins, opens the database when appropriate, activates configuration and logging plugins, attaches events, and starts the extension manager. SQL table access uses `QueryContext` to carry SQLite-derived constraints and selected-column information into a `TablePlugin`.

```mermaid
flowchart TD
    Entry["osquery executable entry point"] --> Init["Initializer"]
    Init --> Flags["Flag registry and gflags"]
    Init --> Registry["Plugin and table registries"]
    Init --> Database["Database and query history"]
    Init --> Config["Active configuration plugin"]
    Init --> Logger["Active logger plugin"]
    Init --> Events["Event factory and subscribers"]
    Init --> Extensions["Extension manager"]
    Init --> Scheduler["Scheduled query execution"]
    Scheduler --> QueryState["Query history and diff state"]
    QueryState --> Logger
    SQL["SQLite statement"] --> Context["QueryContext"]
    Context --> Table["TablePlugin"]
    Table --> Rows["Virtual table rows"]
    Rows --> SQL
    Watcher["WatcherRunner"] --> Worker["osquery worker"]
    Watcher --> Extensions
    Watcher --> Shutdown["Shutdown coordination"]
    Init --> Watcher
```

## Runtime Roles

The same core can run in several roles:

| Role | Core behavior |
| --- | --- |
| Daemon | Uses persistent state, a pidfile, configuration, logging, events, and optional worker supervision. |
| Shell | Uses shell-specific defaults, disables persistent behavior unless explicitly requested, and executes interactive or one-shot SQL. |
| Watcher | Supervises workers and managed extensions, applies resource limits, and normally avoids database and logger work. |
| Worker | Performs the main osquery workload under watcher supervision. The `OSQUERY_WORKER` environment marker skips parent-only setup. |
| Extension | Registers external plugins and tables through the extension manager. |
| Test or utility process | Reuses initialization and shutdown primitives without requiring the full daemon lifecycle. |

## Initialization and Shutdown

`Initializer` performs early process setup, including start-time capture, role detection, flag parsing, optional default flagfile selection, registry initialization, platform setup, signal registration, and status logging. Daemon initialization creates work directories and a pidfile unless the process is ephemeral. Shell initialization selects user-scoped state and disables daemon-oriented facilities by default.

The normal startup sequence is:

```mermaid
sequenceDiagram
    participant Main as "Main process"
    participant Init as "Initializer"
    participant Registry as "Registries"
    participant DB as "Database"
    participant Config as "Configuration plugin"
    participant Logger as "Logger plugin"
    participant Events as "Event factory"
    Main->>Init: Construct and parse flags
    Init->>Registry: Initialize plugins and tables
    Init->>DB: Open and upgrade state when enabled
    Init->>Config: Activate and load configuration
    Init->>Logger: Activate and initialize result logging
    Init->>Events: Attach event subscribers
    Init-->>Main: Startup complete
```

Shutdown requests are idempotent. Any thread can call `requestShutdown`, which stores the first exit code and wakes waiters. The main thread then stops dispatcher services, joins them, ends event loops, shuts down gflags and database state, cancels the alarm thread, and performs platform teardown. `AlarmRunnable` forces termination if graceful shutdown exceeds `alarm_timeout`.

```mermaid
stateDiagram-v2
    [*] --> Running
    Running --> ShutdownRequested: requestShutdown
    ShutdownRequested --> StoppingServices: main thread enters shutdown
    StoppingServices --> StoppingEvents: services joined
    StoppingEvents --> ClosingDatabase: event loops ended
    ClosingDatabase --> PlatformTeardown: database closed
    PlatformTeardown --> [*]: return exit code
    StoppingServices --> ForcedExit: alarm timeout
    ForcedExit --> [*]
```

## Flags and Process Configuration

`FlagDetail` records whether a flag is shell-only, extension-only, CLI-only, or hidden. `FlagInfo` adds the type, default, current value, and description used by help output and configuration introspection. The `Flag` singleton wraps gflags and adds osquery-specific maps for ordinary flags, aliases, and dynamically supplied `custom_` options.

The macros in `flags.h` define the supported policy categories:

- `FLAG` permits command-line, flagfile, and configuration-option use.
- `SHELL_FLAG` is available only to `osqueryi`.
- `EXTENSION_FLAG` is intended for extensions.
- `CLI_FLAG` cannot be set through the configuration `options` object.
- `HIDDEN_FLAG` remains available for compatibility but is omitted from help output.

Flag parsing occurs before plugin activation. This lets configuration, database, watcher, logging, and OpenFrame behavior be selected before their respective services start. The alarm timeout validator rejects values below ten seconds.

## SQL Tables and Query Context

The table layer adapts SQLite virtual-table requests to osquery table plugins. `VirtualTableContent` stores table metadata, aliases, transient constraints, selected columns, and an expiring per-query cache. `QueryContext` is the table generator's optimization interface.

A table implementation can:

- Test whether a column has a specific `ConstraintOperator`.
- Iterate equality, range, pattern, or other expressions without copying constraint data.
- Expand constrained values, such as filesystem glob inputs.
- Avoid computing columns that SQLite did not request.
- Use an in-memory cache when the table and query permit it.
- Generate all rows at once or yield rows through a coroutine.

`ConstraintList` evaluates expressions using SQLite affinity conventions. `VirtualTableContent` and `QueryContext` also preserve column aliases and used-column bitsets so implementations can remain compatible with renamed columns and SQLite indexing hints.

```mermaid
flowchart LR
    Statement["SQLite statement"] --> Planner["SQLite virtual-table planner"]
    Planner --> Context["QueryContext"]
    Context --> Constraints["ConstraintList values"]
    Context --> Columns["Used columns"]
    Context --> Cache["Optional table cache"]
    Constraints --> Plugin["TablePlugin::generate or generator"]
    Columns --> Plugin
    Cache --> Plugin
    Plugin --> Result["QueryData rows"]
```

## Scheduled Queries and Result Diffs

`ScheduledQuery` describes a configured query, including its pack, name, SQL, interval, startup priority, denylist state, and options. The `snapshot` option selects complete result delivery; otherwise the scheduler can report changes. The `removed` option controls whether removed rows are emitted and defaults to reporting them.

`Query` persists historical result sets, epochs, and invocation counters in database-backed storage. On a new execution it compares the previous set with the current set through `diff`, producing `DiffResults` with `added` and `removed` rows. `QueryLogItem` combines those results with identity, execution time, epoch, counter, query name, and decorations before serialization to JSON or event-oriented records.

`QueryPerformance` stores execution count, timestamps, wall, user, and system time, memory usage, and output size. Its CSV representation makes performance data suitable for compact persistence and later reconstruction.

## Logging Contract

`LoggerPlugin` is the pluggable sink for query results and status data. Implementations must provide `logString` and `init`; they may opt into status-line, event, snapshot, or batch handling. `StatusLogLine` preserves severity, source location, message, calendar time, Unix time, and the host identifier.

The logger is activated after configuration loading so that extension-provided or configured logger plugins can be discovered. Early gflags and initialization messages are buffered and passed to `LoggerPlugin::init`. Snapshot results can be routed separately from ordinary strings, while event batches are parsed and forwarded item by item by the default implementation.

## Watcher and Resource Enforcement

`WatcherRunner` monitors the worker and managed extensions. It samples process rows through the SQL process table and tracks CPU deltas, resident memory, parent process identity, restart timing, and sustained latency. `PerformanceChange` converts the configured utilization percentage and polling interval into an allowed CPU-time budget. `LimitDefinition` provides normal, restrictive, and disabled profiles.

When a child exceeds a memory or sustained CPU limit, the watcher logs the reason, warns the child, requests a graceful stop, and escalates to a kill if cleanup does not complete. Rapid worker restarts use exponential backoff and can eventually terminate the watcher. A child whose parent process no longer matches the watcher is reset rather than incorrectly terminated, which protects against PID reuse.

## Host Identity and Platform Services

The system layer provides platform-neutral lifecycle helpers and platform-specific implementations for UUIDs, thread names, privilege handling, COM setup, and teardown. `getHostIdentifier` supports these strategies:

1. `hostname`, the default and current hostname at lookup time.
2. `uuid`, a valid hardware UUID persisted in the database, or a generated UUID when hardware data is absent or a known placeholder.
3. `instance`, a persistent osquery instance UUID.
4. `ephemeral`, a process-lifetime generated UUID.
5. `specified`, the configured identifier.

The same layer tracks process start time, checks platform selectors, and provides `Initializer::PrivateData` for optional pidfile ownership. POSIX builds also support temporary privilege dropping and restoration.

## OpenFrame Integration

When OpenFrame mode is enabled, initialization creates an encryption service, token extractor, authorization manager update, and token refresher. The initial token is read from the configured token path. A token file that is a JWT (three base64url parts), ignoring trailing whitespace, is used as is; anything else is the old encrypted format, decrypted with `--openframe-secret` or, when that flag is empty, with the published key old agents always passed. A failed decrypt is an error and never falls back to the plain format. `--openframe-secret` stays a defined flag for good: gflags exits on an unknown flag, and old agents and stored arguments keep passing it; failures are logged without preventing the rest of the core initialization path from reporting the problem. The integration is therefore attached to startup authentication state rather than to SQL, scheduling, or table generation.

## Component Reference

The detailed component groups are documented in these generated pages:

- [Lifecycle and Configuration](osquery-core/lifecycle/lifecycle.md) covers startup, flags, shutdown, platform setup, and host identity.
- [SQL Execution and Scheduled Results](osquery-core/sql_execution/sql_execution.md) covers virtual tables, query context, scheduled queries, diffs, and performance.
- [Supervision and Logging](osquery-core/supervision-and-logging/supervision-and-logging.md) covers logger contracts, worker monitoring, extension supervision, and resource enforcement.

## Operational Invariants

- Only the main thread may perform the complete `Initializer::shutdown` sequence.
- The first shutdown request owns the stored exit code; a nonzero explicit shutdown return code can override it.
- Watchers do not use persistent database or logger state for ordinary supervision.
- Table generators should honor constraints and selected columns whenever possible to avoid unnecessary system work.
- Scheduled-query persistence must preserve epoch and counter semantics so differential logging remains stable across restarts.
- Hardware UUID placeholders must not become host identifiers.
- External binaries are checked for existence and safe permissions before the watcher launches them.

## Source Locations

The primary implementation files are `osquery/core/flags.h`, `osquery/core/init.cpp`, `osquery/core/plugins/logger.h`, `osquery/core/query.h`, `osquery/core/shutdown.cpp`, `osquery/core/sql/diff_results.h`, `osquery/core/sql/query_performance.h`, `osquery/core/sql/scheduled_query.h`, `osquery/core/system.h`, `osquery/core/system.cpp`, `osquery/core/tables.h`, and `osquery/core/watcher.cpp`.

For the repository source, see [Osquery Core sources](https://github.com/flamingo-stack/osquery/tree/main/osquery/core).
