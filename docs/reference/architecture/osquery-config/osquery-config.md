# Osquery Config

The Osquery Config module loads, validates, transforms, refreshes, and persists osquery configuration. It coordinates configuration plugins, configuration parser plugins, query packs, scheduled queries, watched files, query performance state, and reconfiguration of the wider osquery process.

The module is implemented primarily in [`osquery/config/config.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/config/config.cpp) and defines pack statistics and pack behavior in [`osquery/config/packs.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/config/packs.h).

## Purpose and Scope

Osquery Config provides the runtime boundary between configuration sources and the rest of osquery. A configuration source may be a local file, a remote service, or an extension-backed provider exposed through a `ConfigPlugin`. The module then:

- Requests configuration data through the active `config` plugin.
- Strips supported comments and parses JSON iteratively.
- Enforces root-object, nesting-depth, and size limits.
- Converts the `schedule` object into the main query pack.
- Converts entries in `packs` into inline packs or asks the active plugin to resolve named pack resources.
- Applies configuration parser plugins in a deterministic order.
- Maintains a filtered schedule of packs that are appropriate for the current host.
- Tracks failed scheduled queries and temporarily denylists queries that may have triggered resource limits.
- Detects changed sources using SHA-1 content hashes.
- Optionally backs up configuration data in the osquery database and restores it after a refresh failure.
- Reconfigures registries and event processing after an asynchronous configuration update.

The module is not a configuration format specification by itself. It is the execution and lifecycle layer that interprets configuration data supplied by registered plugins.

## Architecture Overview

```mermaid
flowchart TD
    Source["Configuration source"] --> ConfigPlugin["Active ConfigPlugin"]
    ConfigPlugin --> Config["Config singleton"]
    Config --> Refresh["Refresh and validation"]
    Refresh --> Sources["Source hashes"]
    Refresh --> Packs["Schedule and query packs"]
    Refresh --> Parsers["ConfigParserPlugin registry"]
    Packs --> Filter["Platform, version, shard, and discovery checks"]
    Filter --> Queries["Scheduled queries"]
    Queries --> Database["Persistent database state"]
    Database --> Denylist["Failure denylist and performance data"]
    Config --> Reconfigure["Registry and event reconfiguration"]
    Config --> Backup["Optional configuration backup"]
    Backup --> Database
```

### Principal Runtime Objects

| Object | Responsibility |
| --- | --- |
| `Config` | Owns configuration state, source hashes, files, schedule state, refresh state, and update lifecycle. |
| `ConfigPlugin` | Supplies configuration data, resolves named packs, accepts extension updates, and exposes configuration actions. |
| `ConfigParserPlugin` | Consumes selected top-level configuration properties and updates parser-owned state. |
| `Schedule` | Stores `Pack` objects and exposes only packs whose execution predicate succeeds. |
| `Pack` | Represents discovery queries, scheduled queries, host compatibility requirements, sharding, and activity state. |
| `ConfigRefreshRunner` | Periodically invokes `Config::refresh()` on an interruptible service thread. |
| `PackStats` | Records discovery-query totals, hits, and misses for a pack. |

## Configuration Lifecycle

### Startup

`Config::load()` first verifies that the active configuration plugin exists. It initializes the configured refresh interval and starts `ConfigRefreshRunner` when periodic refresh is enabled and configuration-check mode is not active. It then performs an immediate refresh.

The refresh operation calls the `genConfig` action on the `config` registry. A successful response is passed to `Config::update()`. An unsuccessful response may activate accelerated refresh timing and, when enabled, trigger restoration from the database backup on the first refresh attempt.

```mermaid
sequenceDiagram
    participant Main as "Osquery startup"
    participant Config as "Config"
    participant Plugin as "ConfigPlugin"
    participant Store as "Persistent database"
    participant Runner as "ConfigRefreshRunner"

    Main->>Config: load()
    Config->>Plugin: genConfig
    Plugin-->>Config: source to JSON map
    Config->>Config: update sources
    Config->>Store: persist hashes and schedule state
    Config->>Runner: start periodic refresh when enabled
    Runner->>Config: refresh after each interval
```

### Source Refresh and Change Detection

Configuration is represented as a map from source name to raw JSON text. For each source, `Config::updateSource()` computes a SHA-1 digest before parsing. If the digest is unchanged, the source is skipped and the status code indicates that no reconfiguration is needed.

When a source changes, the module removes the source's previous packs and tracked files, parses the new content, and applies the replacement state. This replacement behavior prevents removed configuration entries from remaining active.

The source hash is protected by `config_hash_mutex_`. Schedule, file, backup, and performance state use separate locks so that asynchronous updates do not concurrently mutate the same structures.

## Parsing and Validation

Before parsing, `stripConfigComments()` removes full-line comments beginning with `#` or `//` and joins lines ending in a backslash. The remaining content is parsed using iterative JSON parsing.

Validation applies two resource-safety limits:

- Maximum configuration size: 1 MiB after comment removal.
- Maximum JSON nesting depth: 32 levels.

The root value must be a JSON object. The depth check traverses objects and arrays iteratively rather than using recursive descent, reducing the risk of stack exhaustion from deeply nested input.

A malformed document, non-object root, oversized document, or excessively deep document produces a failure status and prevents the changed source from being accepted as valid configuration.

## Packs and Scheduling

The `schedule` object is converted into a special `main` pack. The module copies the schedule contents into a pack document under `queries`, then adds that pack to the active `Schedule`.

The `packs` object supports two representations:

1. An inline JSON object, which is converted directly into a `Pack`.
2. A string resource identifier, which is sent to the active configuration plugin through the `genPack` action and then parsed as a returned pack document.

A multi-pack response can use the name `*`. In that case, each member of the returned object becomes a separately named pack.

`Pack` evaluates platform and minimum-version requirements, optional shard requirements, and discovery queries. A pack is exposed by the schedule iterator only when `Pack::shouldPackExecute()` returns true. Discovery statistics are represented by `PackStats`:

- `total`: discovery evaluations attempted.
- `hits`: discovery evaluations that allowed the pack to run.
- `misses`: discovery evaluations that rejected the pack.

The schedule can remove one pack, remove a pack from a specific source, remove all packs from a source, and collect SQL queries grouped by source and pack. Removing a pack also removes files associated with that pack source key.

```mermaid
flowchart LR
    Json["Parsed configuration"] --> Main["Main schedule"]
    Json --> PackDefs["Pack definitions"]
    PackDefs --> Inline["Inline Pack"]
    PackDefs --> Resource["Named pack resource"]
    Resource --> Plugin["ConfigPlugin genPack"]
    Plugin --> Resolved["Resolved Pack"]
    Main --> Schedule["Schedule"]
    Inline --> Schedule
    Resolved --> Schedule
    Schedule --> Eligibility["Eligibility checks"]
    Eligibility --> Active["Active scheduled queries"]
```

## Configuration Parser Plugins

Configuration parser plugins are registered under `config_parser`. Each parser declares the top-level keys it understands. During `applyParsers()`, the module copies matching object or array values into parser-owned JSON documents and calls the parser's `update()` method.

The `options` parser is always applied first because other parsers may depend on flags or options established by it. All remaining parsers are then applied in registry order. Scalar values supplied where an object or array is required are rejected for that parser with a warning, while unrelated parser keys are ignored.

`Config::reset()` resets the schedule, source state, refresh service, and every parser. `ConfigParserPlugin::reset()` clears the stored values for all declared keys, and `setUp()` recreates the corresponding empty categories.

## Refresh Behavior and Failure Recovery

`ConfigRefreshRunner` waits for the current refresh interval and then invokes `Config::refresh()`. The wait is interruptible so shutdown can terminate the service cleanly.

When a refresh fails and the current interval equals the normal configured interval, the module switches to `config_accelerated_refresh`. After a later successful refresh, the normal interval is restored. This allows transient configuration failures to be retried sooner without permanently changing the configured policy.

When `config_enable_backup` is active, configuration sources are stored under the `config_persistence.` database prefix. A failed first refresh can restore these values and pass them through the normal update path. Backup writes remove stale persisted source keys before writing the current source map.

The configuration command-line controls are:

| Flag | Meaning |
| --- | --- |
| `config_plugin` | Name of the active configuration plugin; defaults to `filesystem`. |
| `config_check` | Validate configuration and exit without starting the refresh service. |
| `config_dump` | Print returned configuration content and request shutdown. |
| `config_refresh` | Normal refresh interval in seconds; zero disables periodic refresh. |
| `config_accelerated_refresh` | Retry interval after a failed refresh; defaults to 300 seconds. |
| `config_enable_backup` | Enable database-backed configuration backup and restoration. |

TLS-prefixed aliases map to the corresponding refresh flags for compatibility with TLS configuration deployments.

## Failure Handling and Persistent Query State

The module records the currently executing scheduled query in persistent settings before execution. When query performance is recorded successfully, the executing-query marker is cleared unless a resource limit was hit.

On construction, `Schedule` restores a prior failed query marker. If the watchdog is enabled, that query is added to a denylist for 24 hours. The denylist is persisted as query-name and expiration-time pairs.

`Config::scheduledQueries()` evaluates denylisted queries before invoking its caller's predicate:

- Expired entries are removed and persisted.
- Queries whose configuration explicitly disables denylisting are allowed.
- Event queries may bypass denylisting when event denylist enforcement is disabled.
- Active denylisted queries are skipped when the caller does not request denylisted entries.

The schedule tracks which denied queries have already been logged so frequent schedule traversal does not spam the logs.

## Query Performance and Result Cleanup

`recordQueryStart()` stores the query's execution marker and a last-executed timestamp. `recordQueryPerformance()` updates cumulative and last-observed wall time, user time, system time, memory change, output size, execution count, and last execution time in the query-performance database.

When configuration changes, the module compares old and new SQL grouped by pack and query name. It removes performance data for deleted packs and queries, and resets performance data when SQL text changes.

`purge()` removes saved query results and interval metadata for queries that no longer exist in the active schedule and have not run for approximately one week. Corrupt timestamps are deleted rather than trusted.

## Reconfiguration After Updates

An update can arrive asynchronously from a configuration plugin or an extension. After changed sources are applied, a loaded core process reconfigures registries other than event publishers and subscribers, then signals `EventFactory::configUpdate()`.

Loggers are configured separately so each active logger receives its `configure()` call. This ensures logger configuration is updated even when the broader registry path has special handling. Extension processes forward updates through the config registry so the core process can apply the same source data.

## Thread Safety and State Boundaries

The implementation uses dedicated synchronization for independently mutable state:

- `config_hash_mutex_`: per-source content hashes and aggregate configuration hash.
- `config_refresh_mutex_`: refresh and validity state.
- `config_backup_mutex_`: database-backed configuration backup and restoration.
- `config_schedule_mutex_`: packs, scheduled queries, denylist state, and schedule traversal.
- `config_files_mutex_`: source file categories and tracked paths.
- `config_performance_mutex_`: query performance records.

The `Config` object is a process-wide singleton. Callers should use `Config::get()` rather than constructing configuration managers directly. `Config::reset()` is the supported lifecycle operation for tests and controlled reinitialization.

## Configuration Plugin Actions

`ConfigPlugin::call()` supports a small action protocol:

| Action | Required fields | Result |
| --- | --- | --- |
| `genConfig` | None | Returns a source-to-content configuration map. |
| `genPack` | `name`, `value` | Resolves a named pack resource. |
| `update` | `source`, `data` | Applies one source update through `Config`. |
| `option` | `name` | Returns the current value of a flag. |

Unknown actions and missing required fields return failure statuses. The base `genPack()` implementation is intentionally unimplemented and returns an error, requiring a plugin that supports named pack resources to override it.

## Operational Data Flow

```mermaid
flowchart TD
    RefreshRequest["Refresh request"] --> Generate["ConfigPlugin genConfig"]
    Generate --> Status{{"Request succeeded?"}}
    Status -->|"No"| Retry["Accelerated retry or backup restore"]
    Status -->|"Yes"| Hash["Hash each source"]
    Hash --> Changed{{"Source changed?"}}
    Changed -->|"No"| Loaded["Keep existing state"]
    Changed -->|"Yes"| Parse["Strip comments and parse JSON"]
    Parse --> Validate["Validate size, root, and depth"]
    Validate --> Convert["Build packs and apply parsers"]
    Convert --> Reconfigure["Reconfigure affected registries"]
    Retry --> Loaded
    Loaded --> Complete["Configuration state available"]
    Reconfigure --> Complete
```

## Core Components

### `ConfigRefreshRunner`

`ConfigRefreshRunner` is an `InternalRunnable` named `ConfigRefreshRunner`. Its `start()` method repeatedly waits for the atomic refresh interval, checks for interruption, and calls `Config::refresh()`. It is created by `Config` and registered with the dispatcher only when periodic refresh is enabled.

### `Step`

`Step` is the schedule filter predicate. Its call operator returns `pack->shouldPackExecute()`, allowing Boost's `filter_iterator` to expose only eligible packs during schedule traversal. The predicate is intentionally small; platform, version, shard, discovery, and activity decisions remain encapsulated by `Pack`.

### `PackStats`

`PackStats` is a value type containing `total`, `hits`, and `misses` counters for pack discovery behavior. It is exposed by `Pack::getStats()` and gives callers a compact view of discovery effectiveness without owning scheduling policy.

## Invariants and Extension Guidance

- Configuration sources are replaced atomically at the source level from the perspective of update sequencing: old packs and files are removed before new source data is installed.
- An unchanged source must not trigger parser or schedule reconfiguration.
- The `options` parser runs before other configuration parsers.
- A configuration root must be an object and must remain within the configured size and depth limits.
- Query names from non-main packs are canonicalized with the configured pack delimiter so denylist and performance records use stable keys.
- External registry processes do not restore or save schedule details locally; updates are forwarded through the registry protocol.
- New config plugins should implement `genConfig()` and, when named packs are supported, `genPack()` while preserving the action contract above.
- New parser plugins should expose only the keys they own and tolerate being reset and set up repeatedly.

## Source References

- [Osquery Config implementation](https://github.com/flamingo-stack/osquery/blob/main/osquery/config/config.cpp)
- [Pack and PackStats declarations](https://github.com/flamingo-stack/osquery/blob/main/osquery/config/packs.h)

The available module tree identifies `osquery-core`, `osquery-database`, `osquery-events`, `plugins-config`, and `plugins-logger` as neighboring areas involved in the runtime flow. Their detailed documentation is not linked here because no corresponding documentation files were generated or verified in this run.
