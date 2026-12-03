# Osquery Logger Benchmarks

The Osquery Logger Benchmarks module measures the cost of two logger paths in osquery: status-log delivery through an active logger plugin and direct string logging. It uses Google Benchmark to repeatedly execute each path while a no-op `DummyLoggerPlugin` absorbs output, keeping the measurement focused on logger and registry overhead rather than I/O.

The module is implemented in [`osquery/logger/benchmarks/logger_benchmarks.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/logger/benchmarks/logger_benchmarks.cpp). It is a benchmark module, not a production logger plugin: its logger implementation deliberately discards all messages and returns successful statuses.

## Purpose And Scope

Osquery Logger Benchmarks provides two registered Google Benchmark cases:

- `LOGGER_logstatus_plugin` measures an `INFO` log followed by `relayStatusLogs(true)`.
- `LOGGER_logstring_plugin` measures a direct `logString("{}", "")` call.

Both cases temporarily install a logger named `dummy` in the `logger` registry. The benchmark restores the previously active logger after its loop, then returns global logging flags to benchmark-safe values.

The module is useful when evaluating changes to logger dispatch, status buffering, registry activation, or formatting. It does not measure the cost of writing to a file, sending logs to a remote service, or formatting a realistic payload because `DummyLoggerPlugin` performs no output work.

## Architecture Overview

The benchmark source sits at the intersection of four runtime concerns:

1. Google Benchmark supplies the iteration lifecycle through `benchmark::State`.
2. Osquery core flags control whether logging is enabled and where glog writes.
3. The logger registry selects the active `LoggerPlugin` implementation.
4. The dummy plugin receives calls and returns immediately, isolating framework overhead.

```mermaid
flowchart LR
    BenchmarkRunner["Google Benchmark Runner"] -->|"State iterations"| Cases["Logger Benchmark Cases"]
    Cases -->|"Registry activation"| Registry["Logger Registry"]
    Registry -->|"Dispatch"| Dummy["Dummy Logger Plugin"]
    Cases -->|"Logging API calls"| Logger["Osquery Logger Core"]
    Logger -->|"Status delivery"| Dummy
    Cases -->|"Flag setup and cleanup"| Flags["Global Logging Flags"]
```

## Component Responsibilities

### Logger Benchmark Cases

The two static functions are Google Benchmark callbacks. Each receives a `benchmark::State&` and places only the operation under test inside `while (state.KeepRunning())`.

`LOGGER_logstatus_plugin` initializes both status and ordinary logging before entering its loop. Each iteration emits an `INFO` message and explicitly relays status logs. This combines the normal log call with the status-log handoff used by the osquery logger subsystem.

`LOGGER_logstring_plugin` skips logger initialization and directly measures `logString` with an empty format argument and an empty string argument. The active dummy plugin is installed before the loop so the call is routed through the logger registry.

### Dummy Logger Plugin

`DummyLoggerPlugin` derives from `LoggerPlugin` and overrides the plugin contract needed by the benchmark:

- `usesLogStatus()` returns `true`, allowing the status benchmark to exercise status-log behavior.
- `logString` returns `Status(0)` without consuming the string.
- `init` performs no initialization work.
- `logStatus` returns `Status(0)` without consuming the status-log collection.

Because all output methods are no-ops, benchmark results primarily represent osquery logging dispatch, status relay, registry lookup or activation effects, and the surrounding call path. They should not be interpreted as end-to-end logging throughput.

### Registry Integration

Both cases obtain the process-wide `RegistryFactory`, access the `logger` registry, and add a fresh `DummyLoggerPlugin` under the `dummy` name. The current active logger is saved with `getActive("logger")`, replaced with `setActive("logger", "dummy")`, and restored after the loop.

This is an important isolation boundary: the benchmark does not permanently replace the logger selected by the surrounding benchmark process.

### Logging Flags

The source declares the osquery `disable_logging` flag and changes several global logging settings during execution:

- `FLAGS_disable_logging` is set to `false` before each measured loop.
- The status benchmark disables log-to-stderr and raises the stderr threshold to `WARNING` so its `INFO` message does not produce normal stderr output.
- Cleanup restores log-to-stderr and the stderr threshold, then sets `FLAGS_disable_logging` to `true`.

These are process-global settings. The benchmark assumes the Google Benchmark process is dedicated to benchmark execution and that the callback cleanup runs normally.

## Dependency Relationships

The source includes the following interfaces and libraries:

| Dependency | Role In This Module |
| --- | --- |
| Google Benchmark | Provides `benchmark::State`, iteration control, and benchmark registration through `BENCHMARK`. |
| Osquery core | Supplies the logging initialization and status relay APIs used by the status benchmark. |
| Osquery flags | Exposes the logging control flags changed around each benchmark. |
| Osquery logger | Supplies `LoggerPlugin`, `StatusLogLine`, `logString`, and logger initialization functions. |
| Osquery registry | Supplies `RegistryFactory`, logger registry lookup, plugin registration, and active-plugin switching. |
| Google glog | Supplies `FLAGS_logtostderr`, `FLAGS_stderrthreshold`, and the `LOG` macro used by the status path. |

The module tree also identifies `osquery-core` and `plugins-logger` as related logger ecosystem modules. This benchmark directly exercises the logger abstractions supplied by osquery core and the registry-based plugin model; the provided source does not directly instantiate the filesystem logger implementation.

```mermaid
flowchart TD
    Source["logger_benchmarks.cpp"] --> Benchmark["Google Benchmark"]
    Source --> Core["Osquery Core Logger APIs"]
    Source --> Flags["Osquery Flags"]
    Source --> Registry["Registry Factory"]
    Source --> Glog["Google Glog"]
    Core --> Plugin["LoggerPlugin Contract"]
    Registry --> Plugin
    Plugin --> Dummy["Dummy Logger Plugin"]
```

## Status Logging Benchmark Flow

The status benchmark performs setup before measurement and cleanup afterward. The calls inside the iteration loop are the measured region.

```mermaid
sequenceDiagram
    participant Case as "Status Benchmark"
    participant Registry as "Logger Registry"
    participant Logger as "Osquery Logger"
    participant Dummy as "Dummy Logger Plugin"
    participant Glog as "Google Glog"
    Case->>Case: Set logging flags for measurement
    Case->>Registry: Add and activate dummy plugin
    Case->>Logger: Initialize status logger
    Case->>Logger: Initialize regular logger
    loop Benchmark iterations
        Case->>Glog: Emit INFO message
        Glog->>Logger: Buffer or route log event
        Case->>Logger: relayStatusLogs(true)
        Logger->>Dummy: logStatus(status lines)
        Dummy-->>Logger: Status success
    end
    Case->>Registry: Restore previous active logger
    Case->>Case: Restore output flags and disable logging
```

The source does not expose the internal buffering implementation of `relayStatusLogs`. The documented behavior here is limited to the observable call sequence in the benchmark: an `INFO` log is issued, then the status relay function is invoked, and the active plugin receives the resulting status collection through its `logStatus` override when the logger core dispatches it.

## Direct String Logging Benchmark Flow

The direct string benchmark has a smaller measured path.

```mermaid
sequenceDiagram
    participant Case as "String Benchmark"
    participant Registry as "Logger Registry"
    participant Logger as "Osquery Logger"
    participant Dummy as "Dummy Logger Plugin"
    Case->>Case: Enable logging
    Case->>Registry: Add and activate dummy plugin
    loop Benchmark iterations
        Case->>Logger: logString(format, value)
        Logger->>Dummy: logString("{}", "")
        Dummy-->>Logger: Status success
    end
    Case->>Registry: Restore previous active logger
    Case->>Case: Disable logging
```

The arguments are intentionally minimal: both the format string and the value are empty in the supplied benchmark call. Consequently, the result emphasizes the direct logger path rather than formatting or payload-processing cost.

## Lifecycle And State Management

Each benchmark follows this lifecycle:

1. Enable logging for the measured section.
2. Register a dummy plugin in the logger registry.
3. Save the previously active logger.
4. Activate `dummy`.
5. Run the Google Benchmark loop.
6. Restore the saved active logger.
7. Restore logging-related global flags.

```mermaid
stateDiagram-v2
    [*] --> Preparing
    Preparing --> DummyActive: "Register and activate dummy"
    DummyActive --> Measuring: "Enter KeepRunning loop"
    Measuring --> Measuring: "Execute logger operation"
    Measuring --> Restoring: "Loop complete"
    Restoring --> [*]: "Restore logger and flags"
```

The source does not define an explicit error or exception recovery mechanism around registry activation or flag restoration. Maintainers changing the benchmark should therefore preserve the existing cleanup path and avoid adding operations that can leave process-global logger state modified after the benchmark completes.

## Measurement Interpretation

The two benchmark cases answer different performance questions:

| Case | Main Operation | What It Approximates | What It Excludes |
| --- | --- | --- | --- |
| `LOGGER_logstatus_plugin` | `LOG(INFO)` plus `relayStatusLogs(true)` | Status logging, relay, and dummy-plugin dispatch overhead | Real output, network or filesystem latency, and realistic status payload processing |
| `LOGGER_logstring_plugin` | `logString("{}", "")` | Direct string logging and plugin dispatch overhead | Meaningful formatting, serialization, and output latency |

Compare results across the same build configuration and host conditions. Changes in compiler optimization, glog configuration, benchmark runner behavior, or process-wide logger state can affect results independently of logger implementation changes.

## Maintenance Guidance

When extending this module:

- Keep setup and cleanup outside `state.KeepRunning()` unless setup cost is intentionally part of the measurement.
- Preserve the previous active logger rather than assuming a particular logger name was active.
- Keep the dummy plugin side-effect free if the goal is to measure dispatch overhead.
- If measuring formatting or payload costs, introduce representative inputs explicitly and document that the benchmark no longer isolates dispatch alone.
- Treat logging flags and registry activation as global state that must be restored after every benchmark.
- Register new cases with Google Benchmark and give them names that distinguish the logger path being measured.

## Limitations

The supplied module contains one source file and one benchmark-only plugin. It does not define production logging behavior, persistent output, configuration parsing, query scheduling, or platform-specific logger implementations. The platform-specific behavior of the underlying osquery logger and registry contracts belongs to their respective core modules; this document describes only the interactions visible in the benchmark source.

## Summary

Osquery Logger Benchmarks isolates logger overhead by routing both measured paths to `DummyLoggerPlugin`. The status case measures an `INFO` event followed by status relay, while the string case measures direct `logString` dispatch. Registry activation and global flag management make the tests self-contained, but they also make cleanup essential. Results are best used for relative performance comparisons of logger framework changes, not as estimates of production logging throughput.
