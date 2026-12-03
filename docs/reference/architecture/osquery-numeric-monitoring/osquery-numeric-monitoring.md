# Osquery Numeric Monitoring

The Osquery Numeric Monitoring module provides a process-wide API for recording numeric telemetry points and forwarding them to configured numeric monitoring plugins. It can dispatch points immediately or place them in a pre-aggregation buffer so that delivery occurs periodically through the osquery dispatcher.

The module is implemented by the numeric monitoring interface and runtime in `osquery/numeric_monitoring/numeric_monitoring.h` and `osquery/numeric_monitoring/numeric_monitoring.cpp`.

## Purpose and Scope

Osquery Numeric Monitoring is a delivery layer for numeric measurements. Callers provide:

- A unique point path.
- An integer value represented by `ValueType`.
- An optional preliminary aggregation operation.
- Whether delivery must be synchronous.
- An optional event timestamp.

The module does not itself define a transport, persistence system, or external metrics protocol. Instead, it converts the point into registry-call arguments and invokes the configured numeric monitoring plugin or plugins. The default plugin name is `filesystem`, but the plugin list is controlled by a flag.

The implementation supports these preliminary aggregation names:

| Enumeration | String representation | Meaning |
| --- | --- | --- |
| `None` | `none` | Do not request preliminary aggregation. |
| `Sum` | `sum` | Sum values for the point path. |
| `Min` | `min` | Keep the minimum value. |
| `Max` | `max` | Keep the maximum value. |
| `Avg` | `avg` | Calculate an average. |
| `Stddev` | `stddev` | Calculate standard deviation. |
| `P10` | `p10` | Estimate the tenth percentile. |
| `P50` | `p50` | Estimate the fiftieth percentile. |
| `P95` | `p95` | Estimate the ninety-fifth percentile. |
| `P99` | `p99` | Estimate the ninety-ninth percentile. |

## Architecture Overview

The module has four logical layers: the public recording API, the pre-aggregation buffer, the scheduled flusher, and registry-backed plugins.

```mermaid
flowchart LR
    Caller["Telemetry caller"] --> Record["monitoring::record()"]
    Record --> Enabled{"Monitoring enabled?"}
    Enabled -->|"no"| Drop["Return without dispatch"]
    Enabled -->|"yes"| Mode{"Synchronous or buffering disabled?"}
    Mode -->|"yes"| Dispatch["Dispatch one point"]
    Mode -->|"no"| Cache["Pre-aggregation cache"]
    Timer["Dispatcher service"] --> Flusher["Pre-aggregation flusher"]
    Flusher --> Cache
    Cache --> Dispatch
    Manual["monitoring::flush()"] --> Cache
    Dispatch --> Registry["Registry::call()"]
    Registry --> Plugins["Configured numeric monitoring plugins"]
```

### Public Interface

The public interface is declared in the [numeric monitoring header](https://github.com/flamingo-stack/osquery/blob/main/osquery/numeric_monitoring/numeric_monitoring.h). Its central operations are:

- `monitoring::record(...)` records a point when numeric monitoring is enabled.
- `monitoring::flush()` forces buffered points to be dispatched.
- `monitoring::hostIdentifierKeys()` exposes the field names used for host identification by numeric monitoring plugins.
- `monitoring::recordKeys()` exposes the field names used when a point is passed through the registry.
- `monitoring::registryName()` identifies the registry used for plugin dispatch.

The interface uses `std::chrono::system_clock` for timestamps. `ValueType` is `long long int`, so callers should convert or constrain measurements to the supported integer representation before recording them.

### Runtime Implementation

The [numeric monitoring implementation](https://github.com/flamingo-stack/osquery/blob/main/osquery/numeric_monitoring/numeric_monitoring.cpp) defines the runtime behavior:

- Feature flags control activation, plugin selection, and buffer timing.
- `PreAggregationBuffer` owns the cached points and serializes access with a mutex.
- `PreAggregationFlusher` is an `InternalRunnable` registered with the dispatcher.
- `dispatchOne` maps a point to registry fields and calls the configured plugin registry.
- Conversion helpers map `PreAggregationType` values to and from stable string names.

## Recording Flow

A normal asynchronous recording follows this sequence:

```mermaid
sequenceDiagram
    participant Caller as "Telemetry caller"
    participant API as "monitoring::record"
    participant Buffer as "PreAggregationBuffer"
    participant Service as "PreAggregationFlusher"
    participant Registry as "Plugin registry"
    participant Plugin as "Numeric monitoring plugin"

    Caller->>API: Record path, value, aggregation, and timestamp
    API->>API: Check enable_numeric_monitoring
    API->>Buffer: Add point when buffering is enabled
    Service->>Buffer: Flush after configured interval
    Buffer->>Registry: Dispatch path, value, aggregation, timestamp, and sync
    Registry->>Plugin: Invoke configured plugin
    Plugin-->>Registry: Return plugin status
    Registry-->>Buffer: Return dispatch status
```

When `sync` is true, or when `numeric_monitoring_pre_aggregation_time` is zero, the point bypasses the cache and is dispatched during the `record` call. A synchronous point also carries `sync=true` to the plugin, allowing the plugin to preserve the caller's delivery semantics.

## Feature Flags and Configuration

The implementation declares these flags:

| Flag | Type | Default | Effect |
| --- | --- | ---: | --- |
| `enable_numeric_monitoring` | Boolean | `false` | Enables the public recording path. When false, `record` returns immediately. |
| `numeric_monitoring_plugins` | String | `filesystem` | Comma-separated names of numeric monitoring plugins passed to the registry. |
| `numeric_monitoring_pre_aggregation_time` | Unsigned 64-bit integer | `60` | Buffer flush interval in seconds. A value of `0` disables periodic buffering and causes points to dispatch immediately. |

The module is intentionally disabled by default. Enabling it without a usable configured plugin results in failed dispatches being logged as data loss.

## Dispatch Contract

Each dispatched point is represented as a registry argument map using the keys returned by `recordKeys()`:

| Field | Value |
| --- | --- |
| `path` | Caller-supplied point path. |
| `value` | Decimal string form of the numeric value. |
| `pre_aggregation` | String form of `PreAggregationType`, such as `sum` or `p95`. |
| `timestamp` | String form of the supplied `system_clock` duration count. |
| `sync` | `true` or `false`, indicating the requested delivery mode. |

The registry name is obtained from `registryName()`, and the plugin selection comes from `numeric_monitoring_plugins`. The module treats registry failure as a delivery failure and emits an error containing the registry status. It does not retry failed dispatches and does not persist points after a failed call.

## Buffering and Concurrency

`PreAggregationBuffer` is a process-local singleton. Its first access schedules the `PreAggregationFlusher` service. The service waits for the configured interval and then transfers cached points out of the cache before dispatching them.

The cache transfer is protected by a mutex. The implementation releases the mutex before dispatching the transferred points, which limits the time for which recording is blocked by plugin calls. Points are dispatched in the order returned by the cache's `takePoints()` operation; callers should not assume that plugin delivery is transactional across a batch.

The flusher exits when it is interrupted or when the configured interval becomes zero. The public `flush()` function can be used when a caller must force delivery, but the header explicitly advises using it only when necessary.

## Conversion and Validation

The implementation supplies generic conversions for `PreAggregationType`:

- `to<std::string>(...)` returns the canonical lowercase name.
- `tryTo<PreAggregationType>(...)` accepts only the canonical names and returns an `InvalidArgument` conversion error for unknown input.

An unknown enumeration value passed to the string conversion is logged as an error and produces an empty string. The sentinel `InvalidTypeUpperLimit` is an upper-bound definition rather than a supported aggregation operation and has no string mapping.

## Operational Behavior

### Disabled Monitoring

When `enable_numeric_monitoring` is false, no singleton initialization, buffering, scheduling, or registry call is required by `monitoring::record`. This makes instrumentation calls inexpensive when the feature is not enabled.

### Immediate Delivery

Immediate delivery occurs in either of these cases:

1. The caller sets `sync` to `true`.
2. `numeric_monitoring_pre_aggregation_time` is set to `0`.

In both cases, `dispatchOne` invokes the registry directly. The `sync` field distinguishes an explicitly synchronous call from a point made immediate solely because buffering is disabled.

### Periodic Delivery

With a nonzero interval and `sync=false`, points are added to the pre-aggregation cache. The dispatcher service periodically flushes the cache. The actual aggregation behavior is delegated to the receiving numeric monitoring plugin; the core module forwards the requested aggregation type rather than calculating the aggregate itself.

### Delivery Failures

If `Registry::call` returns a failure, the module logs `Data loss. Numeric monitoring point dispatch failed` with the associated status. There is no in-module retry or durable queue, so plugin availability and plugin configuration are part of the numeric monitoring deployment contract.

## Component Responsibilities

| Component | Responsibility |
| --- | --- |
| `RecordKeys` | Defines the names for path, value, timestamp, aggregation, and synchronization fields. |
| `HostIdentifierKeys` | Defines names used by plugins for host identity information. |
| `PreAggregationType` | Enumerates the aggregation request carried with each point. |
| `FlusherIsScheduled` | Marker type used to retain the one-time scheduling result during singleton initialization. |
| `PreAggregationBuffer` | Stores asynchronous points, protects cache access, and dispatches points. |
| `PreAggregationFlusher` | Runs as a dispatcher service and periodically flushes the buffer. |
| `record` | Public feature-gated entry point for adding a numeric point. |
| `flush` | Public entry point for forcing buffered delivery. |

## Integration Guidance

Callers should use a stable, unique path for each measurement and select an aggregation type that the receiving plugin understands. A typical call is conceptually equivalent to recording a point under a namespaced path with `PreAggregationType::Sum`; the default timestamp is the current system-clock time.

Because the core accepts only `long long int`, measurements that originate as floating-point values require an explicit representation decision before calling `record`. The core does not define scaling, rounding, unit metadata, or schema validation for such values.

Plugin authors should use `recordKeys()`, `hostIdentifierKeys()`, and `registryName()` rather than duplicating field names. They should also honor the `sync` field if their transport supports asynchronous and synchronous delivery modes.

## Dependencies and Boundaries

The module relies on existing osquery infrastructure for:

- Dispatcher lifecycle management through `InternalRunnable` and `Dispatcher::addService`.
- Plugin lookup and invocation through the registry.
- Logging through the osquery logger.
- Enum hashing for the aggregation lookup table.
- The pre-aggregation cache implementation included by `pre_aggregation_cache.h`.

Those dependencies are boundaries rather than additional numeric monitoring responsibilities. The module does not provide a metrics backend, host identity implementation, or plugin-specific storage format.

## Failure Modes and Maintenance Considerations

- Monitoring is silent by design when disabled; an absent point may simply reflect the feature flag.
- A zero interval changes buffering semantics globally for the process.
- Buffered points can be lost if the process exits before a flush or if registry dispatch fails.
- Changing record-key strings is an interface change for numeric monitoring plugins.
- Adding an aggregation enum requires updating both conversion tables and any plugin that interprets the new value.
- The timestamp is serialized as a clock duration count. Consumers must agree on the clock representation and units rather than assuming a formatted wall-clock string.

## Source Files

- [Numeric monitoring interface](https://github.com/flamingo-stack/osquery/blob/main/osquery/numeric_monitoring/numeric_monitoring.h)
- [Numeric monitoring runtime](https://github.com/flamingo-stack/osquery/blob/main/osquery/numeric_monitoring/numeric_monitoring.cpp)
