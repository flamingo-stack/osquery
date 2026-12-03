# Osquery Tables Applications Posix

The Osquery Tables Applications Posix module defines the data contract and public operations used to turn Prometheus scrape responses into osquery table rows. Its visible core component is `PrometheusResponseData`, which associates a raw response payload with the time at which it was collected. The module also declares parsing and scraping operations that bridge remote Prometheus targets and osquery's `QueryData` representation.

The available source is the module's Prometheus metrics header: [prometheus_metrics.h](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/applications/posix/prometheus_metrics.h).

## Purpose And Scope

The module provides two related capabilities:

1. **Collection** — `scrapeTargets` accepts a set of target URLs and records each target's response payload and collection timestamp.
2. **Transformation** — `parseScrapeResults` consumes those recorded responses and appends normalized rows to osquery `QueryData`.

The header exposes declarations and the response data structure, but not the implementation of network access, Prometheus text parsing, error handling, or table registration. Those implementation details should therefore be treated as outside the documented evidence for this module.

## Architectural Position

The module sits at the boundary between Prometheus-compatible application metrics and the osquery table subsystem. The collection side operates on target URLs and response metadata, while the parsing side emits rows through the core table abstraction.

```mermaid
flowchart LR
    Targets["Prometheus Target URLs"] --> Scraper["scrapeTargets"]
    Scraper --> Responses["PrometheusResponseData Map"]
    Responses --> Parser["parseScrapeResults"]
    Parser --> QueryData["osquery QueryData"]
    QueryData --> Table["Applications Metrics Table"]
```

The last node represents the table-facing destination implied by the API. The header does not expose a table class or registration function, so the exact table name and registration path are not specified here.

## Core Components

### PrometheusResponseData

`PrometheusResponseData` is a small transport structure in the `osquery::tables` namespace:

```cpp
struct PrometheusResponseData {
  std::string content;
  std::chrono::milliseconds timestampMS;
};
```

It contains:

| Field | Type | Meaning |
| --- | --- | --- |
| `content` | `std::string` | Raw payload returned by the scraped target. |
| `timestampMS` | `std::chrono::milliseconds` | Timestamp associated with the target response. |

The structure deliberately keeps the payload and timestamp together so that parsing can preserve collection-time context when producing rows.

### Column Constants

The header defines four column-name constants for the table output:

| Constant | Value | Intended row data |
| --- | --- | --- |
| `kColTargetName` | `target_name` | Target associated with the metric. |
| `kColMetric` | `metric_name` | Prometheus metric name. |
| `kColValue` | `metric_value` | Metric value represented in the parsed row. |
| `kColTimeStamp` | `timestamp_ms` | Response timestamp in milliseconds. |

These constants provide a single spelling for the output schema at declaration sites and consumers that share the header.

## Public Operations

### `scrapeTargets`

```cpp
void scrapeTargets(
    std::map<std::string, PrometheusResponseData>& scrapeResults,
    size_t timeoutS = 1);
```

The function accepts a mutable map whose keys are target URLs. Each map value is the destination for the target's response payload and timestamp. The default request timeout is one second when the caller does not provide `timeoutS`.

The API shape implies the following contract:

- The target URL is the map key.
- The response body is stored in `PrometheusResponseData::content`.
- The response timestamp is stored in `PrometheusResponseData::timestampMS`.
- The caller owns the map and can pass the populated map to `parseScrapeResults`.

The declaration does not specify whether failed targets are removed, retained with empty data, logged, or represented through another mechanism. Callers should consult the implementation before relying on a particular failure behavior.

### `parseScrapeResults`

```cpp
void parseScrapeResults(
    const std::map<std::string, PrometheusResponseData>& scrapeResults,
    QueryData& rows);
```

The function accepts a read-only map of target URLs to response records and a mutable `QueryData` result container. Its documented purpose is to parse raw target payloads and append normalized table rows.

The output schema is represented by the four column constants:

```text
target_name | metric_name | metric_value | timestamp_ms
```

Because `rows` is passed by reference, the function is designed to populate a caller-owned result set. The declaration does not state whether existing rows are cleared or preserved, so callers should initialize and manage the container according to the surrounding table implementation.

## Data Flow

```mermaid
sequenceDiagram
    participant Caller
    participant Scraper as ScrapeTargets
    participant Results as Response Map
    participant Parser as ParseScrapeResults
    participant Rows as QueryData

    Caller->>Scraper: Provide target URL map and optional timeout
    Scraper->>Results: Write content and timestamp per target
    Caller->>Parser: Provide populated response map
    Parser->>Rows: Append parsed metric rows
    Parser-->>Caller: Return through mutable QueryData
```

The separation between scraping and parsing allows the two stages to be invoked independently. In particular, parsing can operate on response data that has already been collected, which supports isolated parsing tests and callers that obtain payloads through another mechanism.

## Dependency Relationships

The header includes standard-library facilities and the osquery table API:

```mermaid
flowchart TD
    Module["Osquery Tables Applications Posix"] --> Chrono["C++ chrono"]
    Module --> Map["C++ map"]
    Module --> String["C++ string"]
    Module --> Vector["C++ vector"]
    Module --> Tables["osquery/core/tables.h"]
    Tables --> QueryData["QueryData"]
```

The directly visible dependencies have these roles:

- **`<chrono>`** supplies `std::chrono::milliseconds` for response timestamps.
- **`<map>`** supplies the target-to-response association used by both public functions.
- **`<string>`** supplies target URLs, payloads, and schema-name values.
- **`<vector>`** is included by the header, although no vector appears in the exposed declarations or `PrometheusResponseData` definition.
- **`<osquery/core/tables.h>`** supplies osquery table types, including `QueryData`.

The module tree identifies `osquery-core` as the source of the core table abstractions. This module directly consumes the `QueryData` type through the included osquery table header, while the concrete implementation dependencies are not present in the supplied component code.

## Processing Model

The intended processing model is a two-stage pipeline:

```mermaid
flowchart TD
    Start["Start"] --> Input["Target URL Map"]
    Input --> Collect["Collect Response Payloads"]
    Collect --> Stamp["Associate Millisecond Timestamp"]
    Stamp --> Parse["Parse Prometheus Payloads"]
    Parse --> Emit["Emit QueryData Rows"]
    Emit --> Finish["Finish"]
```

At a conceptual level, each emitted row carries the target identity, metric identity, metric value, and response timestamp. The exact handling of labels, comments, malformed samples, duplicate metrics, and numeric conversion is not defined in the header and must not be inferred from the declarations alone.

## Output Schema

The declared output names are suitable for querying application metrics in a relational table form:

| Column | Description | Evidence |
| --- | --- | --- |
| `target_name` | The target URL associated with the scraped response. | `kColTargetName` and the scrape-result map key. |
| `metric_name` | The parsed Prometheus metric name. | `kColMetric`. |
| `metric_value` | The parsed metric value. | `kColValue`. |
| `timestamp_ms` | The response timestamp expressed in milliseconds. | `kColTimeStamp` and `timestampMS`. |

The header does not declare SQL column types. Consumers should use the table implementation or generated schema as the authoritative source for type coercion and nullability.

## Platform Considerations

The module is classified as POSIX-oriented in the module tree, but the supplied header itself contains no platform-specific system calls or conditional compilation. Its visible data model uses portable C++ standard-library types and osquery core table types.

Consequently, platform-specific behavior is expected to reside in the implementation or in lower-level networking facilities rather than in the exposed response structure. The header alone does not establish differences between Linux, macOS, or other POSIX environments.

## Error And Timeout Boundaries

The `timeoutS` parameter establishes a caller-configurable timeout boundary for scraping, with a default of one second. The public API does not expose an error return value or an error collection. This means the implementation must communicate failures through behavior such as result contents, logging, status mechanisms, or exceptions, but the supplied code does not identify which mechanism is used.

For maintainers, the important boundary is:

- **Before scraping:** callers configure the target map and timeout.
- **After scraping:** callers inspect the populated `PrometheusResponseData` values or proceed to parsing.
- **During parsing:** callers provide mutable `QueryData`; parsing behavior for invalid payloads is implementation-defined.

## Extension And Maintenance Guidance

Changes to this module should preserve the relationship between the declared constants and the emitted row schema. In particular:

1. Update all schema consumers when changing a column constant.
2. Preserve millisecond timestamp semantics when changing timestamp storage.
3. Keep target identity available while parsing so rows remain attributable to a scrape source.
4. Treat timeout changes as behavioral changes because they affect collection latency and availability.
5. Verify parser behavior against the Prometheus payload forms accepted by the implementation, not only the declarations in the header.
6. Keep `QueryData` interactions consistent with the osquery core table API.

## Limitations Of This Documentation

The supplied component is a header and does not include function bodies, table registration, query constraints, parser grammar, HTTP client behavior, or tests. This documentation therefore describes the public contract and data flow that can be established from the declarations. Details such as authentication, TLS, retries, label normalization, HTTP status handling, and malformed-input behavior require the corresponding implementation and test sources before they can be documented accurately.

## Source Reference

- [Prometheus metrics header](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/applications/posix/prometheus_metrics.h)
