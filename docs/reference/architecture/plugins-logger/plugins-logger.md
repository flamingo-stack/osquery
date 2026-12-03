# Plugins Logger

The Plugins Logger module provides the filesystem-backed logger plugin used by osquery. It adapts the generic `LoggerPlugin` contract to persistent files, separating differential query results, snapshot data, and status messages into distinct logging paths. The module is registered under the logger category with the `filesystem` implementation name.

The available source contract is defined in [`plugins/logger/filesystem_logger.h`](https://github.com/flamingo-stack/osquery/blob/main/plugins/logger/filesystem_logger.h). The implementation details are intentionally hidden behind the private `impl` structure, so this document distinguishes the observable interface from behavior that must be confirmed in the corresponding implementation source.

## Purpose And Scope

The Plugins Logger module is responsible for four related concerns:

- Initializing the filesystem logger through `setUp()` and `init()`.
- Writing differential results to a distinct destination through `logString()`.
- Writing snapshot data to a distinct destination through `logSnapshot()`.
- Forwarding status records to the Glog-backed status channel through `logStatus()`.

The module does not define the logger abstraction itself. It derives from `LoggerPlugin`, which is supplied by the osquery core plugin layer. It also includes filesystem and registry facilities so that the logger can persist output and become discoverable through osquery's plugin registry.

## Architectural Position

The logger sits between osquery producers and two output mechanisms: filesystem persistence for query data and Glog for status output. The core layer supplies the logger lifecycle and status-record model; the filesystem logger supplies the concrete destination behavior.

```mermaid
flowchart LR
    Producers["Query And Status Producers"] --> LoggerContract["LoggerPlugin Contract"]
    LoggerContract --> FilesystemLogger["Filesystem Logger Plugin"]
    FilesystemLogger --> QueryFiles["Differential And Snapshot Files"]
    FilesystemLogger --> Glog["Glog Status Output"]
    Registry["Plugin Registry"] --> FilesystemLogger
    CoreStatus["StatusLogLine Records"] --> FilesystemLogger
```

### Module Relationships

| Related area | Role in the Plugins Logger module |
| --- | --- |
| `LoggerPlugin` | Base abstraction overridden by `FilesystemLoggerPlugin`. |
| `StatusLogLine` | Structured status input consumed by `logStatus()` and passed to `init()`. |
| Filesystem subsystem | Provides the file-oriented services used by the logger. |
| Registry factory | Registers the concrete logger as `filesystem` in the `logger` category. |
| Glog integration | Receives status output and can write directly to files after logger initialization. |

These relationships are derived from the includes, inheritance, method signatures, and registration statement in the supplied header. The header does not expose concrete path names, rotation rules, serialization formats, or buffering policy.

## Core Component: Filesystem Logger Implementation State

The only module-specific indexed component is the private `impl` declaration:

```cpp
struct impl;
std::unique_ptr<impl> pimpl_{nullptr};
```

This is a Pimpl boundary. `FilesystemLoggerPlugin` owns its implementation state through a `std::unique_ptr`, which keeps filesystem-specific details out of the public header and reduces header-level coupling. Because the structure is only forward declared in the supplied source, its fields and synchronization strategy are not part of the documented public API.

The ownership lifecycle is:

```mermaid
flowchart TD
    Construct["Construct FilesystemLoggerPlugin"] --> Allocate["Create Private Implementation State"]
    Allocate --> Operate["Run Logger Lifecycle And Writes"]
    Operate --> Destroy["Destroy Plugin"]
    Destroy --> Release["Release Unique Implementation State"]
```

## Public Lifecycle

### Construction And Setup

`FilesystemLoggerPlugin()` constructs the plugin. `setUp()` is the explicit setup hook and returns a `Status`, allowing initialization failures to be reported to the caller.

The class also overrides `init(const std::string& name, const std::vector<StatusLogLine>& log)`. Its documented purpose is to initialize the logger after osquery has begun. The header calls out a special behavior: this filesystem logger is the only logger that returns an error during initialization, enabling Glog to write directly to files. Callers should therefore treat the initialization result as meaningful rather than assuming that logger initialization always succeeds.

```mermaid
sequenceDiagram
    participant Core as Osquery Core
    participant Plugin as Filesystem Logger
    participant Files as Filesystem
    participant Glog as Glog
    Core->>Plugin: Construct plugin
    Core->>Plugin: setUp()
    Plugin->>Files: Prepare filesystem logging state
    Core->>Plugin: init(name, status log)
    Plugin->>Glog: Configure status output
    Plugin-->>Core: Return initialization status
```

The filesystem preparation and Glog configuration steps represent the responsibilities implied by the interface and comments. Exact calls, ordering, and failure recovery require the implementation source.

### Destruction

`~FilesystemLoggerPlugin()` releases plugin resources. The private `std::unique_ptr<impl>` provides automatic cleanup for the opaque implementation state when the plugin is destroyed.

## Logging Operations

### Differential Results

`logString(const std::string& s)` logs differential results. The class comment specifies that differential data is written to a distinct path. The method returns `Status`, so callers can detect failures such as unavailable destinations or unsuccessful writes.

### Snapshot Data

`logSnapshot(const std::string& s)` logs snapshot data to a distinct path. Although both query-writing methods accept strings, they are separate virtual operations so the implementation can apply different destinations or policies to differential and snapshot output.

### Internal File Writer

The private helper `logStringToFile(const std::string& s, const std::string& filename, bool empty = false)` centralizes file-oriented writing. Its parameters indicate three inputs:

- The serialized content to write.
- The destination filename.
- An optional `empty` mode, defaulting to `false`, likely used to control empty-content handling.

The exact meaning of `empty`, including whether it truncates, creates, or permits an empty file, is not defined by the header and should not be inferred as a stable external contract.

```mermaid
flowchart TD
    Differential["Differential Result String"] --> LogString["logString()"]
    Snapshot["Snapshot String"] --> LogSnapshot["logSnapshot()"]
    LogString --> SharedWriter["logStringToFile()"]
    LogSnapshot --> SharedWriter
    SharedWriter --> Destination["Distinct Filesystem Destination"]
    Destination --> WriteStatus["Status Result"]
```

### Status Records

`logStatus(const std::vector<StatusLogLine>& log)` writes a batch of structured status records to Glog. Each `StatusLogLine` contains:

- `severity`: an integer severity level modeled after Glog.
- `filename` and `line`: the source location that emitted the message.
- `message`: the formatted status text.
- `calendar_time`: an ASCII timestamp.
- `time`: a Unix timestamp.
- `identifier`: the host identifier associated with the flush operation.

The identifier is specifically documented as potentially being added after the original status event, because host-identifier lookup can involve database access. Consumers should therefore interpret it as flush-time context rather than necessarily event-time context.

```mermaid
sequenceDiagram
    participant Source as Status Source
    participant Core as Logger Core
    participant Plugin as Filesystem Logger
    participant Glog as Glog
    Source->>Core: Produce status records
    Core->>Plugin: logStatus(status records)
    Plugin->>Glog: Write formatted status output
    Glog-->>Plugin: Report output status
    Plugin-->>Core: Return Status
```

## Plugin Registration

The registration statement is:

```cpp
REGISTER(FilesystemLoggerPlugin, "logger", "filesystem");
```

This makes the plugin discoverable under the `logger` registry category with the implementation key `filesystem`. The registration key is the integration point used by configuration or startup code that selects the filesystem logger. The supplied header does not specify the selection flag, configuration file property, or default logger choice.

```mermaid
flowchart LR
    Selection["Logger Selection"] --> Registry["Registry Factory"]
    Registry --> Category["logger Category"]
    Category --> Name["filesystem Name"]
    Name --> Instance["FilesystemLoggerPlugin Instance"]
```

## End-To-End Processing Flows

### Query Result Flow

The expected high-level flow for query output is:

```mermaid
flowchart TD
    QueryEngine["Query Engine"] --> ResultType{{"Differential Or Snapshot?"}}
    ResultType -->|"Differential"| DifferentialPath["logString()"]
    ResultType -->|"Snapshot"| SnapshotPath["logSnapshot()"]
    DifferentialPath --> FileWriter["logStringToFile()"]
    SnapshotPath --> FileWriter
    FileWriter --> Filesystem["Filesystem Output"]
    FileWriter --> ResultStatus["Return Status"]
```

The diagram describes the virtual-method split exposed by the header. It does not assert a particular query engine caller or file naming convention.

### Startup And Status Flow

```mermaid
flowchart TD
    Startup["Osquery Startup"] --> Setup["setUp()"]
    Setup --> Init["init(name, status log)"]
    Init --> GlogConfig["Glog File Configuration"]
    GlogConfig --> StatusBatch["Status Record Batch"]
    StatusBatch --> LogStatus["logStatus()"]
    LogStatus --> StatusOutput["Glog Status Output"]
```

The special initialization comment is operationally important: an initialization error may be part of the intended handoff that lets Glog write directly to files. Startup code should preserve and interpret the returned status instead of silently discarding it.

## Error Handling And Operational Considerations

Every write-oriented public method returns `Status`, including `setUp()`, `logString()`, `logSnapshot()`, and `logStatus()`. Integrators should check these results and decide whether logging failure is recoverable, should trigger a fallback, or should affect process startup.

The header establishes these constraints:

- Setup can fail.
- Logger initialization has intentionally unusual error behavior.
- Differential and snapshot writes have separate operations and destinations.
- Status output is routed through Glog rather than through the query-data file writer.
- Private implementation state is owned by the plugin and is not exposed to callers.

The header does not establish the following details:

- Destination directories or filenames.
- File permissions and ownership.
- Append versus truncate behavior.
- Rotation, retention, compression, or batching.
- Thread-safety guarantees.
- Encoding or serialization of the input strings.
- Retry behavior after a failed write.

Those details should be documented only after inspecting the implementation source and its tests.

## Extension And Maintenance Guidance

When changing the Plugins Logger module:

1. Preserve the `LoggerPlugin` override signatures unless the core logger contract changes with the modification.
2. Keep differential and snapshot handling distinct, because callers use separate virtual methods and the API promises distinct paths.
3. Preserve the registry category and implementation name unless all logger selection paths are updated together.
4. Keep `impl` ownership exception-safe through the existing `std::unique_ptr` boundary.
5. Return meaningful `Status` values from setup, initialization, and write operations.
6. Treat `StatusLogLine::identifier` as potentially flush-time data when changing status formatting or enrichment.
7. Add or update tests for filesystem failures, empty input behavior, initialization errors, and status forwarding when the implementation behavior changes.

## Public API Summary

| Symbol | Kind | Responsibility |
| --- | --- | --- |
| `FilesystemLoggerPlugin` | Class | Filesystem-backed implementation of `LoggerPlugin`. |
| `FilesystemLoggerPlugin()` | Constructor | Creates the logger plugin. |
| `~FilesystemLoggerPlugin()` | Destructor | Releases plugin and private implementation state. |
| `setUp()` | Override | Performs logger setup and reports a `Status`. |
| `logString()` | Override | Writes differential result data. |
| `logSnapshot()` | Override | Writes snapshot data. |
| `init()` | Override | Initializes the logger after osquery startup begins. |
| `logStatus()` | Override | Writes structured status records to Glog. |
| `logStringToFile()` | Private helper | Shared file-writing operation for string-based log data. |
| `impl` | Private structure | Opaque implementation state owned by `pimpl_`. |

## Source And Evidence Boundary

The module tree identifies `osquery.plugins.logger.filesystem_logger::impl` as the core component, and the supplied source defines the public class interface and registration. Related core types identify the status-record schema used by the logger. No concrete implementation body, test file, configuration schema, or generated child module was supplied for this module; accordingly, this document avoids asserting undocumented paths, formats, defaults, or concurrency behavior.
