# Linux Events Service

The Linux Events Service manages the lifecycle of Linux event collection for the Osquery Experimental Linuxevents module. It is a final `InternalRunnable` constructed with a reference to `BPFProcessEventsTable`, allowing the service to forward collected events to the queryable table.

## Responsibilities

- Receive the destination table in the constructor.
- Start collection in the overridden `start()` hook.
- Stop collection and release service resources in the overridden `stop()` hook.
- Keep implementation-specific state behind `std::unique_ptr<PrivateData>`.

The service header does not expose the event-source implementation, scheduling strategy, filtering rules, or error propagation policy.

## Architecture

```mermaid
flowchart LR
    Runnable["InternalRunnable lifecycle"] --> Start["start()"]
    Start --> Source["Linux event source"]
    Source --> Batch["ILinuxEvents EventList"]
    Batch --> Table["BPF Process Events Table"]
    Runnable --> Stop["stop()"]
    Stop --> Source
```

The table is borrowed by reference, not owned by the service. Therefore, the table must remain alive for the complete service lifetime, and shutdown should prevent further event delivery before table destruction.

## Lifecycle

```mermaid
stateDiagram-v2
    [*] --> Created
    Created --> Running: start()
    Running --> Stopping: stop()
    Stopping --> [*]
```

`LinuxEventsService` delegates the details of collection to its private implementation state. The public lifecycle contract is deliberately small so the event source can evolve without changing service consumers.

## Maintenance Guidance

Keep startup and shutdown symmetric. Any producer subscription, worker, descriptor, or callback established by `start()` must be removed or made quiescent by `stop()`. Changes to the table lifetime contract should be reviewed together with changes to the service constructor and event-delivery path.
