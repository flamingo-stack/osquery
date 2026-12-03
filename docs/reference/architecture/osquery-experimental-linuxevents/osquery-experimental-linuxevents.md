# Osquery Experimental Linuxevents

The Osquery Experimental Linuxevents module connects Linux process-event collection to the osquery table and service lifecycle. It is an experimental integration built around the `tob::linuxevents::ILinuxEvents` event interface: the table accepts event batches, retains them behind private implementation state, and exposes them through the osquery SQL table-plugin contract. A long-running service owns the collection lifecycle and coordinates startup and shutdown.

The module contains two cooperating parts, documented in the child pages below:

- [BPF Process Events Table](osquery-experimental-linuxevents/bpf_process_events_table/bpf_process_events_table.md) adapts Linux event batches to osquery table rows.
- [Linux Events Service](osquery-experimental-linuxevents/linux_events_service/linux_events_service.md) manages the background runnable that starts and stops event collection.

## Purpose and Scope

Osquery Experimental Linuxevents provides a narrow bridge between a Linux events producer and osquery's queryable data model. Its public headers show three important responsibilities:

1. Construct a `BPFProcessEventsTable` through an expected-result factory.
2. Receive `ILinuxEvents::EventList` batches and make them available to `TablePlugin::generate`.
3. Run collection through `LinuxEventsService`, an `InternalRunnable` with explicit `start` and `stop` hooks.

The implementation details of the private state are intentionally hidden behind `std::unique_ptr` members. This keeps event-buffer representation and service bookkeeping out of the public interface.

## Architecture Overview

```mermaid
flowchart LR
    Producer["Linux event producer"] -->|"EventList batches"| Table["BPF Process Events Table"]
    Table -->|"TablePlugin rows"| SQL["osquery SQL query engine"]
    Service["Linux Events Service"] -->|"start and stop lifecycle"| Producer
    Service -->|"receives table reference"| Table
    Factory["Expected factory"] -->|"creates shared table"| Table
```

The service is constructed with a reference to the table. This makes the table the hand-off point between event collection and SQL consumption while allowing service lifecycle management to remain separate from row generation.

## Component Responsibilities

### Event Table

`BPFProcessEventsTable` is a final osquery `TablePlugin`. Its interface defines:

- `create()`, which returns an `Expected<Ptr, ErrorCode>` and can report `MemoryAllocationFailure`.
- `name()`, which exposes the table's registered name.
- `addEvents(...)`, which accepts a `tob::linuxevents::ILinuxEvents::EventList`.
- `columns()`, which describes the SQL schema.
- `generate(QueryContext&)`, which materializes rows for a query.

The class is non-copyable and owns opaque state through `std::unique_ptr<PrivateData>`. This is appropriate for a table that may receive events asynchronously while queries read a stable osquery-facing representation; synchronization and buffering policy are implementation concerns rather than part of the header contract.

See [BPF Process Events Table](osquery-experimental-linuxevents/bpf_process_events_table/bpf_process_events_table.md) for the component-level contract.

### Collection Service

`LinuxEventsService` is a final `InternalRunnable`. Its constructor receives a `BPFProcessEventsTable&`, binding the service to the table it will populate. The protected `start()` and `stop()` methods define the runnable lifecycle, while `PrivateData` stores opaque service state.

The service does not expose event records directly. Instead, it orchestrates collection and forwards event batches to the table. This separation keeps the producer lifecycle independent from SQL query execution.

See [Linux Events Service](osquery-experimental-linuxevents/linux_events_service/linux_events_service.md) for the lifecycle contract.

## Event And Query Flow

```mermaid
sequenceDiagram
    participant Service as "Linux Events Service"
    participant Producer as "Linux events producer"
    participant Table as "BPF Process Events Table"
    participant Query as "SQL query engine"

    Service->>Producer: Start event collection
    Producer-->>Service: EventList batch
    Service->>Table: addEvents(EventList)
    Query->>Table: generate(QueryContext)
    Table-->>Query: TableRows
    Service->>Producer: Stop event collection
```

The header-level contract does not prescribe whether collection is polling- or callback-based, how events are filtered, or how long rows remain available. Those behaviors belong to the implementation and should be verified against the source before relying on them operationally.

## Ownership And Error Handling

The table factory returns a shared pointer wrapped in `Expected`, making allocation failure explicit at construction time. Once created, the table owns its private data through a unique pointer and cannot be copied. The service borrows the table through a reference; therefore, the table must outlive the service.

The public error enumeration currently contains `MemoryAllocationFailure`. No other failure modes are declared by the provided table header. Callers should therefore treat producer, kernel, and runtime errors as implementation-specific unless additional source documentation defines them.

## Platform And Dependency Context

This module is Linux-focused and uses the `tob::linuxevents::ILinuxEvents` interface as its event-source boundary. It also depends on osquery's core table abstractions, dynamic table-row support, expected-result utilities, and dispatcher runnable lifecycle. The available module tree identifies the broader Linux events and table infrastructure, but this module's supplied public headers directly expose only the interfaces described above.

## Lifecycle Summary

```mermaid
stateDiagram-v2
    [*] --> Constructed
    Constructed --> Running: start()
    Running --> Running: addEvents(EventList)
    Running --> Stopped: stop()
    Stopped --> [*]
```

A safe integration sequence is to create the table, construct the service with that table, start the service, allow event batches to reach `addEvents`, and stop the service before destroying the table. The exact registration and thread-affinity rules are implementation details and should be checked in the module source when extending this experiment.

## Maintenance Guidance

When changing this module, preserve the boundary between event collection and SQL row generation. Changes to the event schema should be reflected together in the table's `columns()` and `generate()` implementations. Changes to startup or shutdown should preserve the `InternalRunnable` lifecycle and ensure that event delivery cannot continue after the table has been destroyed.
