# BPF Process Events Table

The BPF Process Events Table adapts Linux process-event batches to osquery's table-plugin interface. Its public contract is declared by `BPFProcessEventsTable`, a final `TablePlugin` that accepts `tob::linuxevents::ILinuxEvents::EventList` values and exposes query results through osquery SQL.

## Responsibilities

- Construct instances through `create()`.
- Report allocation failure with `ErrorCode::MemoryAllocationFailure`.
- Expose the registered table name through `name()`.
- Accept event batches through `addEvents(...)`.
- Describe the SQL schema through the overridden `columns()` method.
- Generate query rows through the overridden `generate(QueryContext&)` method.

The implementation stores opaque state in `std::unique_ptr<PrivateData>`. The header intentionally does not expose buffering, synchronization, event transformation, or retention policy.

## Architecture

```mermaid
flowchart LR
    Events["Linux event batch"] --> Add["addEvents(EventList)"]
    Add --> State["Private table state"]
    Query["SQL query"] --> Generate["generate(QueryContext)"]
    State --> Generate
    Generate --> Rows["TableRows"]
```

`BPFProcessEventsTable` is non-copyable. Its factory returns `Expected<Ptr, ErrorCode>`, so callers must handle construction failure before handing the table to the service.

## Lifecycle And Ownership

The table owns its private state and is intended to outlive the `LinuxEventsService` that receives its reference. Event producers should stop delivering batches before the table is destroyed. Exact locking and row-retention behavior must be verified in the implementation because they are not specified by the supplied header.

## Extension Guidance

When changing event fields, update the table schema and row-generation logic together. Preserve the `ILinuxEvents::EventList` boundary and keep allocation failures explicit through the existing `Expected` return type.
