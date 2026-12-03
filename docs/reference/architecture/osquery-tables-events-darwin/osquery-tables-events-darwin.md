# Osquery Tables Events Darwin

## Purpose

The Osquery Tables Events Darwin module exposes macOS event streams as osquery event-table rows. It adapts native Darwin publishers for disk arbitration, file-system changes, IOKit hardware notifications, OpenBSM audit records, and event-tap interaction signals into the common `EventSubscriber` model.

The module is table-facing code. It does not itself implement the underlying operating-system publishers; instead, each subscriber registers with the relevant publisher, converts callback context into a `Row`, and emits that row through the event-subscription framework.

## Architecture Overview

```mermaid
flowchart LR
    Sources["macOS Event Sources"] --> Publishers["Darwin Event Publishers"]
    Publishers --> Subscribers["Registered Event Subscribers"]
    Subscribers --> Rows["osquery Event Rows"]
    Rows --> Queries["Event Tables and Scheduled Queries"]

    Sources --> Disk["Disk Arbitration"]
    Sources --> Files["FSEvents"]
    Sources --> Hardware["IOKit"]
    Sources --> Audit["OpenBSM Audit"]
    Sources --> Taps["Event Taps"]

    Disk --> Subscribers
    Files --> Subscribers
    Hardware --> Subscribers
    Audit --> Subscribers
    Taps --> Subscribers
```

Each subscriber follows the same broad lifecycle:

1. The registry discovers the subscriber through `REGISTER`.
2. `init()` establishes whether the subscriber is available and may create an initial subscription.
3. `configure()` creates or refreshes subscriptions when configuration-dependent inputs are required.
4. The publisher invokes `Callback` with event and subscription contexts.
5. The callback maps native fields to a row and calls `add`.

## Sub-Modules

| Sub-module | Responsibility |
| --- | --- |
| [Storage and File Events](storage_and_file_events.md) | Converts disk-arbitration and FSEvents notifications into disk and file event rows. |
| [Hardware and User Interaction Events](hardware_and_user_interaction_events.md) | Handles IOKit device attach and detach notifications and event-tap interaction callbacks. |
| [OpenBSM Process and Login Events](openbsm_process_and_login_events.md) | Decodes process lifecycle and OpenSSH login audit records, including process ancestry tracking. |
| [OpenBSM Socket Events](openbsm_socket_events.md) | Decodes audited connect, bind, and accept operations and enriches them with process information. |

## Event Flow

```mermaid
sequenceDiagram
    participant OS as "macOS Source"
    participant Pub as "Event Publisher"
    participant Sub as "Event Subscriber"
    participant Row as "osquery Row"

    OS->>Pub: Emit native event
    Pub->>Sub: Invoke Callback
    Sub->>Sub: Decode context and apply filters
    Sub->>Row: Populate normalized columns
    Sub->>Pub: Add row to event stream
```

## Common Design Patterns

### Registry-Based Discovery

Every subscriber is registered under the `event_subscriber` registry with a stable name such as `disk_events`, `file_events`, `hardware_events`, `process_events`, `user_events`, `socket_events`, or `user_interaction_events`. This allows the event framework to instantiate and configure the implementation without hard-coding each class into the table layer.

### Publisher-Specific Contexts

The callbacks use strongly typed event and subscription contexts supplied by the Darwin event publishers. The subscription context carries filters such as a file path, category, OpenBSM event ID, or disk scope. The event context carries native event data such as paths, device identifiers, audit tokens, socket addresses, and timestamps.

### Row Normalization

Native values are converted to osquery-compatible row values. Examples include:

- Disk and hardware callbacks map native strings and flags directly into descriptive columns.
- FSEvents adds the configured category and a transaction identifier, then decorates file changes with file metadata and hashes.
- OpenBSM decoders translate audit tokens into process, identity, status, command-line, environment, address, and timestamp columns.
- Socket events normalize IPv4 and IPv6 addresses and represent connect, bind, and accept as an action column.

## Configuration and Availability

File subscriptions are rebuilt from configured file paths. Socket auditing is conditional: `OpenBSMNetEvSubscriber` refuses initialization when socket auditing is disabled or the global audit facility is disabled. Other subscribers use their publisher's availability and configuration behavior.

The source code shown for this module does not define a separate public configuration schema. Deployment-specific event enablement therefore depends on the surrounding osquery event framework, Darwin publisher configuration, and the operating system's audit and notification services.

## Platform Scope and Limitations

This module is Darwin-specific and depends on macOS facilities including FSEvents, Disk Arbitration, IOKit, Event Taps, and OpenBSM. It should not be treated as a portable implementation of event tables on Linux or Windows.

Important implementation boundaries include:

- Disk subscriptions explicitly exclude physical-disk events.
- File callbacks ignore events with an empty action and dynamically listen below newly mounted paths.
- Socket callbacks ignore UNIX-domain socket tokens and emit only records with a remote address.
- Process-parent relationships are best-effort and depend on observing the corresponding fork event before the child emits an execution event.
- User-interaction callbacks currently emit an empty row after receiving an event context; the subscriber is structurally present but does not yet expose interaction fields.

## Source Components

The module is implemented by these source files:

- `osquery/tables/events/darwin/disk_events.cpp`
- `osquery/tables/events/darwin/file_events.cpp`
- `osquery/tables/events/darwin/hardware_events.cpp`
- `osquery/tables/events/darwin/openbsm_events.cpp`
- `osquery/tables/events/darwin/socket_events.cpp`
- `osquery/tables/events/darwin/user_interaction_events.cpp`

The shared publisher and event-framework behavior is supplied by the surrounding osquery event components, especially the Darwin event publishers and the common event-subscriber abstractions.
