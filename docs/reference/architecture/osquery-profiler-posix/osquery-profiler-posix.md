# Osquery Profiler Posix

The Osquery Profiler Posix module provides scoped resource and wall-clock profiling for instrumented osquery code. A `CodeProfiler` instance captures process or thread resource usage when it is created, then records the elapsed differences when it is destroyed. The implementation is intended for query and operation instrumentation, where the caller supplies one or more metric name prefixes.

The module is implemented in `osquery/profiler/posix/code_profiler.cpp`. Its two platform-facing data types are the POSIX `rusage` structure and the `timeval` structure. The profiler converts selected resource counters and timestamps into numeric monitoring measurements.

## Purpose And Scope

The Osquery Profiler Posix module measures the cost of a scoped operation without requiring the operation to call explicit start and stop methods. Its responsibilities are to:

- Select an operating-system resource scope appropriate to the platform.
- Capture resource counters and a monotonic wall-clock timestamp at scope entry.
- Capture the same values at scope exit.
- Calculate counter, CPU-time, and elapsed wall-time differences.
- Publish each measurement through osquery numeric monitoring.
- Report unsupported counters, failed resource queries, and counter-overflow conditions through osquery logging.

The module does not define a query scheduler, persist measurements itself, or format results for a user-facing table. Numeric monitoring owns the downstream aggregation and flushing behavior.

## Architectural Position

The profiler is a POSIX implementation behind the shared `CodeProfiler` abstraction. It uses the following neighboring capabilities conceptually:

- **Code Profiler interface:** Supplies the profiler abstraction and the `CodeProfiler` declaration.
- **Numeric Monitoring:** Receives measurements and applies minimum and sum pre-aggregation.
- **Logger:** Reports failed `getrusage` calls, unsupported fields, and possible counter overflow.
- **Operating-system resource APIs:** Provide `getrusage`, `rusage`, `timeval`, and a monotonic clock source.

The module tree also identifies `osquery-core`, `osquery-config`, and other osquery components as separate artifacts. This implementation directly includes the numeric monitoring and logging interfaces rather than depending on those artifacts' higher-level scheduling or configuration behavior.

```mermaid
flowchart LR
    Caller["Instrumented Operation"] --> Profiler["CodeProfiler Scope"]
    Profiler --> Start["Start rusage and steady clock"]
    Profiler --> Finish["End rusage and steady clock"]
    Start --> Diff["Difference Calculation"]
    Finish --> Diff
    Diff --> Monitor["Numeric Monitoring"]
    Diff --> Logger["Osquery Logger"]
    Resource["POSIX Resource APIs"] --> Start
    Resource --> Finish
```

## Component Structure

The implementation contains a public `CodeProfiler` lifecycle and private helpers in the translation unit.

### `CodeProfiler`

`CodeProfiler` is the scoped entry point. Its constructor accepts an initializer list of string names and creates private profiling state. Its destructor takes a final snapshot and records measurements for every supplied name.

The destructor-based design gives the profiler an important behavior: measurements are emitted when the scope exits, including ordinary return paths and paths that destroy the object during stack unwinding. The supplied names are retained as metric prefixes and are not otherwise interpreted by this file.

### `CodeProfilerData`

`CodeProfilerData` is a private state holder containing:

- An `Expected<struct rusage, RusageError>` start snapshot.
- A `std::chrono::steady_clock` start timestamp.

Its constructor performs the initial `getrusage` call and captures the wall-clock start time. `takeRusageData` transfers the stored resource snapshot to the caller, while `getWallTime` exposes the monotonic timestamp.

### `rusage`

The POSIX `rusage` structure supplies resource counters. This implementation reads maximum resident set size, block input and output counts, user CPU time, and system CPU time. The structure is captured both at construction and destruction so that interval metrics can be calculated.

### `timeval`

The `timeval` structure represents the user and system CPU-time fields returned by `rusage`. The implementation converts seconds and microseconds to integer milliseconds before calculating differences.

### Internal Measurement Helpers

The anonymous-namespace helpers divide the work into four stages:

1. Select the `getrusage` scope and retrieve a snapshot.
2. Convert `timeval` values to milliseconds.
3. Calculate differences for integer counters and time values.
4. Publish measurements using the supplied metric names.

```mermaid
classDiagram
    class CodeProfiler {
        -names_ : vector~string~
        -code_profiler_data_ : CodeProfilerData
        +CodeProfiler(names : initializer_list~string~)
        +~CodeProfiler()
    }
    class CodeProfilerData {
        -rusage_data_ : Expected~rusage, RusageError~
        -wall_time_ : steady_clock time_point
        +getWallTime()
        +takeRusageData()
    }
    class rusage {
        +ru_maxrss
        +ru_inblock
        +ru_oublock
        +ru_utime
        +ru_stime
    }
    class timeval {
        +tv_sec
        +tv_usec
    }
    CodeProfiler *-- CodeProfilerData
    CodeProfilerData --> rusage
    rusage --> timeval
```

## Platform Selection

The implementation selects the resource scope through `getRusageWho`:

- On Linux, it uses `RUSAGE_THREAD`, which measures the thread executing the profiled operation.
- On other supported POSIX platforms, it uses `RUSAGE_SELF`, which measures the calling process.

Linux also defines `_GNU_SOURCE` before system headers are included so that the Linux-specific `RUSAGE_THREAD` constant is available. This means the same source file preserves a more granular thread scope on Linux while retaining a portable process scope elsewhere.

```mermaid
flowchart TD
    Begin["Select resource scope"] --> Linux{{"Linux build?"}}
    Linux -->|"Yes"| Thread["Use RUSAGE_THREAD"]
    Linux -->|"No"| Self["Use RUSAGE_SELF"]
    Thread --> Snapshot["Call getrusage"]
    Self --> Snapshot
    Snapshot --> Result{{"Call succeeds?"}}
    Result -->|"Yes"| Store["Store rusage snapshot"]
    Result -->|"No"| Error["Return FatalError"]
```

## Measurement Lifecycle

A typical lifecycle is as follows:

1. The caller creates `CodeProfiler` with one or more names.
2. `CodeProfilerData` calls `getrusage` and stores the initial `rusage` result.
3. `CodeProfilerData` records a `steady_clock` timestamp.
4. The caller performs its operation.
5. The `CodeProfiler` destructor creates an ending `CodeProfilerData`, which takes a second resource snapshot and timestamp.
6. The implementation computes resource and CPU-time differences.
7. The implementation computes the wall-clock duration from the two monotonic timestamps.
8. Each valid measurement is recorded twice, once with minimum pre-aggregation and once with sum pre-aggregation.

```mermaid
sequenceDiagram
    participant Caller as Instrumented Operation
    participant Profiler as CodeProfiler
    participant OS as Resource APIs
    participant Metrics as Numeric Monitoring
    participant Log as Logger
    Caller->>Profiler: Construct with metric names
    Profiler->>OS: Capture start rusage
    OS-->>Profiler: Start snapshot or error
    Profiler->>Profiler: Capture steady clock
    Caller->>Caller: Execute operation
    Caller->>Profiler: Scope exit and destructor
    Profiler->>OS: Capture end rusage
    OS-->>Profiler: End snapshot or error
    Profiler->>Profiler: Calculate resource and time differences
    Profiler->>Metrics: Record minimum and sum measurements
    Profiler->>Log: Report unsupported or invalid conditions
```

## Metric Model

For every supplied name, the helper forms a metric entity by concatenating the name, a period, and a metric suffix. For example, a caller-provided name such as `query` produces entities such as `query.time.wall.millis`.

The implementation records these metrics:

| Metric Suffix | Source | Meaning |
| --- | --- | --- |
| `rss.max.kb` | Ending `ru_maxrss` | Maximum resident set size reported by the operating system |
| `rss.increase.kb` | Ending minus starting `ru_maxrss` | Increase in the reported resident set size during the scope |
| `input.load` | `ru_inblock` difference | Block input operations attributed to the resource scope |
| `output.load` | `ru_oublock` difference | Block output operations attributed to the resource scope |
| `time.user.millis` | `ru_utime` difference | User CPU time consumed during the scope |
| `time.system.millis` | `ru_stime` difference | System CPU time consumed during the scope |
| `time.total.millis` | User plus system CPU-time difference | Total CPU time consumed during the scope |
| `time.wall.millis` | Ending steady-clock time minus starting time | Elapsed monotonic wall-clock duration |

The `rusage` time fields are converted from seconds and microseconds to milliseconds before their differences are recorded. Wall-clock duration is also recorded in milliseconds, using `steady_clock` so that system clock adjustments do not change the elapsed-time calculation.

## Measurement Publication

The `record` helper publishes each valid value through `monitoring::record`. It emits two entries for each metric entity:

- `PreAggregationType::Min`, preserving the minimum observed value for aggregation.
- `PreAggregationType::Sum`, preserving the total observed value for aggregation.

Both entries use the monitoring flag passed as `true` by this implementation. The profiler therefore delegates aggregation semantics and later delivery to numeric monitoring rather than maintaining counters locally.

```mermaid
flowchart LR
    Names["Metric Names"] --> Entity["name plus metric suffix"]
    Value["Calculated Value"] --> Record["monitoring::record"]
    Entity --> Record
    Record --> Minimum["Minimum Pre-Aggregation"]
    Record --> Sum["Sum Pre-Aggregation"]
```

## Error And Edge Handling

### Failed Resource Snapshot

`callRusage` invokes `getrusage`. A successful call returns the populated `rusage` structure. A failure returns `RusageError::FatalError` with the error code and a quoted error message derived from `errno`.

If the starting snapshot fails, the destructor logs the start error and does not calculate resource differences. If the ending snapshot fails, it logs the ending error. Wall-clock recording is performed only inside the successful-start branch, so a missing start snapshot prevents all measurements for that profiler instance.

### Unsupported Fields

A zero ending value is treated as an unsupported `rusage` field by the integer-difference helper. The implementation logs that the field is not supported and does not record a measurement for it. This behavior is applied to the maximum resident set size field and to the counter-based interval fields through their shared helper.

### Counter Overflow Or Regression

For interval counters, a value is recorded only when the ending value is greater than or equal to the starting value. If the ending value is smaller, the implementation logs a warning about a possible overflow and skips that metric. This protects the monitoring stream from publishing a large, invalid wrapped difference.

### Time Conversion

CPU-time values are converted to milliseconds before subtraction. The conversion uses seconds plus microseconds and truncates to whole milliseconds. As a result, sub-millisecond differences are not represented in the published time metrics.

## Data And Control Flow

The following flow summarizes how a name becomes a monitoring event.

```mermaid
flowchart TD
    Construct["Construct CodeProfiler"] --> StartRusage["Capture starting rusage"]
    StartRusage --> StartClock["Capture starting steady clock"]
    StartClock --> Scope["Profiled scope runs"]
    Scope --> EndRusage["Capture ending rusage"]
    EndRusage --> ResourceDiff["Calculate rusage differences"]
    StartClock --> WallDiff["Calculate wall-clock difference"]
    ResourceDiff --> MetricNames["Expand metric names"]
    WallDiff --> MetricNames
    MetricNames --> Publish["Publish monitoring values"]
    ResourceDiff --> Diagnostics["Log unsupported or regressed fields"]
    EndRusage --> Diagnostics
```

## Threading And Scope Considerations

On Linux, the resource snapshot is thread-specific because the implementation uses `RUSAGE_THREAD`. A `CodeProfiler` should therefore be created and destroyed on the thread whose work is being measured. Moving the profiler object across threads can make the start and end observations refer to different executing contexts and should be avoided.

On non-Linux POSIX platforms, `RUSAGE_SELF` measures the calling process. Concurrent activity in the same process can consequently contribute to the process-level counters. The wall-clock measurement remains scoped to the profiler object's construction and destruction, but CPU and resource counters follow the operating-system resource scope described above.

## Build And Runtime Characteristics

The source includes POSIX resource and time headers, Boost formatting utilities, osquery logging, numeric monitoring, and the shared code-profiler declaration. It contains no configuration-file parsing, network communication, filesystem traversal, or persistent storage.

At runtime, the module is passive until a caller constructs `CodeProfiler`. Its observable effects are:

- Two resource snapshots per successful profiling scope.
- Numeric monitoring records for supported measurements.
- Diagnostic log entries when snapshots fail, fields are unsupported, or counters regress.

The module tree lists the Osquery Profiler Posix artifact alongside other platform-specific osquery artifacts. The ecosystem metadata records no upstream dependencies or downstream consumers for the repository as a whole; the direct source-level interfaces used here are still the logging, numeric monitoring, and shared profiler APIs visible in the implementation.

## Maintenance Guidance

Changes to this module should preserve the following invariants:

- Keep the start and end resource scopes consistent for a given platform.
- Keep elapsed wall-time based on a monotonic clock.
- Preserve metric suffix compatibility because monitoring consumers may rely on the existing entity names.
- Continue skipping unsupported fields instead of publishing misleading zero values.
- Continue rejecting decreasing interval counters as possible overflow or reset conditions.
- Ensure every newly measured counter has an explicit unit in its metric suffix or documentation.
- Consider thread scope when changing Linux profiling behavior.

The implementation is intentionally small, but its metric names and platform-selection behavior form an integration boundary with numeric monitoring and with code that uses `CodeProfiler`.
