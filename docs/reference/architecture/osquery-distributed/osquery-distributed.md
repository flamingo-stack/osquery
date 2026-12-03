# Osquery Distributed

The Osquery Distributed module coordinates SQL work received from a remote distributed-query plugin, executes that work locally, and batches query results for delivery back to the remote service. It defines request and result contracts, JSON serialization boundaries, query scheduling, duplicate-query protection, discovery-query handling, and query-performance accounting.

The implementation is centered in `osquery/distributed/distributed.h`. Transport-specific behavior is supplied by a `DistributedPlugin` implementation, such as `TLSDistributedPlugin`. The module defines the plugin contract but does not define a network protocol itself.

Source: [distributed.h](https://github.com/flamingo-stack/osquery/blob/main/osquery/distributed/distributed.h)

## Responsibilities

- Represent distributed work with `DistributedQueryRequest`, containing a query identifier and SQL text.
- Represent execution outcomes with `DistributedQueryResult`, containing the request, rows, columns, status, and message.
- Convert both structures between C++ objects, RapidJSON values, and JSON strings.
- Manage pulling work, accepting pending queries, executing queries, and flushing results.
- Track running queries and deny repeated work for a configured period.
- Record performance statistics for distributed queries.

## Architecture Overview

The module is an orchestration layer between a remote service, a distributed transport plugin, and the local SQL engine.

```mermaid
flowchart LR
    Remote["Distributed Service"] -->|"Work JSON"| Plugin["Distributed Plugin"]
    Plugin -->|"getQueries"| Coordinator["Distributed Coordinator"]
    Coordinator -->|"SQL"| Engine["SQL Engine"]
    Engine -->|"Rows and Status"| Coordinator
    Coordinator -->|"Result JSON"| Plugin
    Plugin -->|"writeResults"| Remote
    Coordinator --> State["Query State and Performance"]
```

The repository module tree identifies `plugins-distributed` as the transport-facing companion and `osquery-core` as the source of query, status, table, and performance types used by this module. The distributed module owns the orchestration contract; those surrounding modules own their respective runtime primitives.

## Core Data Model

### Distributed Query Request

`DistributedQueryRequest` is a small value object with two public fields:

| Field | Type | Meaning |
| --- | --- | --- |
| `query` | `std::string` | SQL text to execute. |
| `id` | `std::string` | Server-assigned identifier used to correlate work and results. |

The default constructor creates an empty request. Serialization helpers expose the request as a RapidJSON object or a JSON string. Deserialization helpers perform the inverse conversion and return a `Status` so callers can reject malformed input.

### Distributed Query Result

`DistributedQueryResult` captures one completed request:

| Field | Type | Meaning |
| --- | --- | --- |
| `request` | `DistributedQueryRequest` | The originating query and correlation identifier. |
| `results` | `QueryData` | Rows produced by the SQL engine. |
| `columns` | `ColumnNames` | Column names associated with the result set. |
| `status` | `Status` | Success or failure of query processing. |
| `message` | `std::string` | Additional diagnostic or processing information. |

Its parameterized constructor keeps the request, result rows, schema, status, and message together so a batch can be serialized without losing correlation or error context.

## Plugin Contract

`DistributedPlugin` derives from the osquery `Plugin` abstraction and exposes three operations:

- `getQueries(std::string& json)` obtains pending work from the remote service.
- `writeResults(const std::string& json)` submits completed work.
- `call(const PluginRequest& request, PluginResponse& response)` is the plugin dispatch entry point.

Concrete plugins implement the transport operations. The tree includes `TLSDistributedPlugin`, whose public interface provides `setUp`, `getQueries`, and `writeResults`, with separate read and write URI state. This separation allows the coordinator to remain independent of TLS or another transport mechanism.

```mermaid
classDiagram
    class Plugin {
        <<interface>>
        +call(request, response) Status
    }
    class DistributedPlugin {
        <<abstract>>
        +getQueries(json) Status
        +writeResults(json) Status
        +call(request, response) Status
    }
    class TLSDistributedPlugin {
        +setUp() Status
        +getQueries(json) Status
        +writeResults(json) Status
    }
    Plugin <|-- DistributedPlugin
    DistributedPlugin <|-- TLSDistributedPlugin
```

## Query Lifecycle

A normal lifecycle is driven by a caller that periodically pulls work and runs pending queries.

```mermaid
flowchart TD
    Start["Periodic Distributed Cycle"] --> Pull["pullUpdates"]
    Pull --> Accept["acceptWork"]
    Accept --> Pending["Pending Query Queue"]
    Pending --> Decision{{"Queries Pending?"}}
    Decision -->|"No"| Cleanup["cleanupExpiredRunningQueries"]
    Decision -->|"Yes"| Run["runQueries"]
    Run --> Execute["Execute SQL and Record Status"]
    Execute --> Add["addResult"]
    Add --> Flush["flushCompleted"]
    Flush --> Cleanup
    Cleanup --> Start
```

### Pulling And Accepting Work

`pullUpdates` retrieves a JSON payload through the configured distributed plugin. `acceptWork` parses that payload and updates internal state. The documented work format maps query identifiers to SQL strings under a `queries` object.

The work may also contain discovery queries. Discovery controls whether a corresponding distributed query is enqueued:

- A query with no corresponding discovery query is enqueued.
- A discovery query that returns one or more rows enables its corresponding query.
- A discovery query that returns no rows prevents its corresponding query from being enqueued.

This lets the remote service describe conditional work without requiring the coordinator to execute every query unconditionally.

### Selecting And Executing Queries

`getPendingQueries` returns SQL strings waiting for execution. `popRequest` removes the request associated with a query from the database and returns its identifier and SQL text.

`runQueries` processes queued work. For each request, the coordinator can use `checkAndSetAsRunning` to prevent duplicate execution, run the SQL through the local query facilities, collect rows and columns, and create a `DistributedQueryResult`. `setAsNotRunning` or `setKeyAsNotRunning` releases the corresponding running marker after processing.

The currently executing request identifier is available through the static `getCurrentRequestId` accessor and is updated with `setCurrentRequestId`. This provides correlation context while a query is being executed.

### Flushing Results

Completed results are accumulated in the coordinator's `results_` collection. `getCompletedCount` reports the number waiting to be sent. `serializeResults` serializes the batch and clears the collected results, while `flushCompleted` sends the completed batch through the plugin.

```mermaid
sequenceDiagram
    participant S as Distributed Service
    participant P as Distributed Plugin
    participant D as Distributed Coordinator
    participant Q as SQL Engine
    S->>P: Provide work payload
    D->>P: getQueries
    P-->>D: Work JSON
    D->>D: acceptWork
    D->>Q: Execute pending SQL
    Q-->>D: Rows, columns, and status
    D->>D: addResult
    D->>D: serializeResults
    D->>P: writeResults
    P-->>S: Result JSON
```

## Duplicate Protection And Denylisting

The coordinator hashes query text with `hashQuery`, using a SHA-256 hexadecimal digest. The hash can be used as a stable key for running-state and denylist bookkeeping without using the full SQL text as the key.

`checkAndSetAsRunning` has two behaviors:

1. If the query is not marked as running, it marks it and returns `false`.
2. If it is already marked, it returns whether the current time is still within the configured denylist period.

`denylistDuration` reports the configured duration, and `denylistedQueryTimestampExpired` determines whether a stored timestamp has expired. `cleanupExpiredRunningQueries` removes stale running entries so a query can become eligible again after the denylist period.

```mermaid
stateDiagram-v2
    [*] --> Available
    Available --> Running: checkAndSetAsRunning
    Running --> Denylisted: Duplicate within duration
    Running --> Available: setAsNotRunning
    Denylisted --> Available: Timestamp expires
    Denylisted --> Denylisted: Duplicate request
```

This mechanism prevents repeated work caused by polling, retries, or overlapping responses while still allowing a query to run again after the configured interval.

## Performance Accounting

The coordinator stores per-query `QueryPerformance` values in `performance_`. `monitorNonnumeric` runs a query while collecting performance information. `recordQueryPerformance` records the query name, elapsed time, number of output rows, and process-table samples used by the performance calculation.

This accounting is separate from the result payload: result serialization communicates query output and status, while performance data supports runtime monitoring and diagnostics.

## Serialization Boundary

Each data structure has four public conversion helpers:

- Serialize to a RapidJSON object.
- Serialize to a JSON string.
- Deserialize from a RapidJSON value.
- Deserialize from a JSON string.

All helpers return `Status`. Callers should check the status before using the output object or forwarding a payload to a plugin. The boundary is important because transport plugins exchange strings, while the coordinator operates on typed C++ structures.

```mermaid
flowchart LR
    Request["Distributed Query Request"] -->|"serialize"| Json["JSON Payload"]
    Json -->|"deserialize"| Request2["Typed Request"]
    Result["Distributed Query Result"] -->|"serialize"| Json2["JSON Payload"]
    Json2 -->|"deserialize"| Result2["Typed Result"]
```

## Error And State Handling

`Status` is used throughout the interface to communicate parsing, transport, and execution outcomes. A result preserves the status and message alongside any rows, allowing failed work to be correlated with its request instead of being reduced to an unassociated error.

The important state transitions are:

- Work is received but is not considered executable until accepted.
- Discovery results can suppress dependent work.
- A query is marked running before execution to avoid duplicate processing.
- Completed output remains buffered until serialization and flushing.
- Expired running markers are cleaned up so stale state does not permanently block work.

The header exposes the `DistributedTests` friendship and names tests for workflow, denylisted execution, running-state handling, and discovery behavior. These names document the intended behavioral seams even though test implementation details are outside this module description.

## Integration Guidance

When implementing or changing a distributed transport:

1. Derive from `DistributedPlugin`.
2. Implement `getQueries` so it returns the expected work JSON and a meaningful `Status`.
3. Implement `writeResults` so it accepts the serialized result contract and preserves query identifiers.
4. Keep transport setup and endpoint details inside the plugin rather than in `Distributed`.
5. Preserve error status and messages when converting between plugin payloads and `DistributedQueryResult`.

When changing query execution behavior:

1. Preserve request identifiers through `popRequest`, execution, and result creation.
2. Keep running-state updates balanced across success, failure, and cleanup paths.
3. Preserve discovery semantics so conditional queries are neither over-executed nor silently dropped.
4. Continue recording performance data for distributed executions.
5. Validate every serialization and deserialization `Status` before using the resulting object.

## Component Reference

| Component | Role |
| --- | --- |
| `DistributedQueryRequest` | Typed query text and identifier pair. |
| `DistributedQueryResult` | Typed execution result and diagnostics. |
| `DistributedPlugin` | Abstract transport and plugin-dispatch contract. |
| `Distributed` | Work queue, execution, denylist, batching, and performance coordinator. |
| `serializeDistributedQueryRequest` and related helpers | Request JSON conversion. |
| `serializeDistributedQueryResult` and related helpers | Result JSON conversion. |
| `hashQuery` | SHA-256 query key generation. |
| `denylistDuration` | Reads the configured denylist interval. |
| `denylistedQueryTimestampExpired` | Tests expiration of a denylist timestamp. |

## Scope And Limitations

This documentation is based on the supplied public header and module tree. The header specifies contracts and workflow responsibilities, but not the exact JSON field names produced by every serializer, database schema details, polling interval, or transport authentication behavior. Those details should be confirmed in the corresponding implementation and concrete plugin before building an external integration.
