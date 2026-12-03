# Supervision and Logging

The Supervision and Logging sub-module provides pluggable result and status logging plus worker and extension health enforcement.

## Core Components

- `StatusLogLine` carries severity, source location, message, timestamps, and host identity.
- `LimitDefinition` stores normal, restrictive, and disabled watchdog limits.
- `PerformanceChange` records sampled CPU, memory, interval, and parent-process data.

## Logging

`LoggerPlugin` routes query strings, snapshots, status lines, individual events, and event batches. A plugin must implement `logString` and `init`, and may opt into `logStatus`, `logEvent`, snapshot routing, or batch handling. Early startup status records are buffered until the active logger is initialized.

## Watchdog Behavior

`WatcherRunner` monitors workers and managed extensions. It checks process liveness, parent identity, resident memory, CPU utilization over a configured interval, sustained latency, and restart frequency. Violations cause a graceful stop followed by forced termination if cleanup exceeds its timeout. Rapid worker restarts use backoff and eventually request process shutdown.

```mermaid
flowchart TD
    Watcher["WatcherRunner"] --> Sample["Process sample"]
    Sample --> CPU["CPU and latency limits"]
    Sample --> Memory["Memory limit"]
    Sample --> Parent["Parent identity check"]
    CPU --> Decision["Health decision"]
    Memory --> Decision
    Parent --> Decision
    Decision --> Continue["Continue monitoring"]
    Decision --> Stop["Graceful stop and forced kill"]
    Stop --> Shutdown["Shutdown request when unrecoverable"]
```

## Source Locations

See [Osquery Core sources](https://github.com/flamingo-stack/osquery/tree/main/osquery/core) for `plugins/logger.h` and `watcher.cpp`.
