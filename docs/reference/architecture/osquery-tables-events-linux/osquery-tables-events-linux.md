# Osquery Tables Events Linux

## Purpose

The Osquery Tables Events Linux module adapts Linux kernel and userspace event publishers into osquery event subscribers. It converts udev, audit, and syslog notifications into rows that can be queried through osquery event tables.

The module is event-driven rather than snapshot-based. Subscribers register with an event publisher, receive callbacks for matching events, normalize publisher data, and place rows into the eventing buffer. Query behavior such as retention and maximum buffered results is supplied by the common event-subscriber framework.

The implementation is distributed across these source files:

- `osquery/tables/events/linux/hardware_events.cpp` — udev hardware events.
- `osquery/tables/events/linux/process_events.cpp` — successful process execution, creation, and signal-related audit events.
- `osquery/tables/events/linux/process_file_events.h` — state and record types for audit-based file activity tracking.
- `osquery/tables/events/linux/syslog_events.cpp` — syslog records.
- `osquery/tables/events/linux/user_events.cpp` — audit user-event records.

## Architecture Overview

The module has a thin subscriber layer over shared Linux publishers. The publishers decode operating-system event sources; this module applies table-specific filtering and row construction.

```mermaid
flowchart LR
    Kernel["Linux Kernel Events"] --> Udev["Udev Event Publisher"]
    Kernel --> Audit["Audit Event Publisher"]
    SyslogSource["Syslog Source"] --> Syslog["Syslog Event Publisher"]
    Udev --> Hardware["Hardware Event Subscriber"]
    Audit --> Process["Process Event Subscriber"]
    Audit --> File["Process File Event Subscriber"]
    Audit --> User["User Event Subscriber"]
    Syslog --> SyslogTable["Syslog Event Subscriber"]
    Hardware --> Buffer["Event Table Buffer"]
    Process --> Buffer
    File --> Buffer
    User --> Buffer
    SyslogTable --> Buffer
    Buffer --> SQL["osquery SQL Queries"]
```

### Publisher And Subscriber Boundaries

- `UdevEventPublisher` supplies device metadata and action information to `HardwareEventSubscriber`.
- `AuditEventPublisher` supplies grouped audit records to the process, process-file, and user subscribers.
- `SyslogEventPublisher` supplies already-parsed syslog fields to `SyslogEventSubscriber`.
- The common `EventSubscriber` implementation owns subscription registration, event buffering, expiry, and batch insertion.
- Core table types such as `Row`, `QueryContext`, and event subscription contexts are supplied by the osquery core and events libraries.

## Event Processing Lifecycle

Each subscriber follows the same broad lifecycle:

1. The registry constructs the subscriber by its event-subscriber name.
2. `init()` creates a subscription context and registers a callback.
3. A Linux publisher receives or assembles an operating-system event.
4. The publisher invokes the subscriber callback with an event context and subscription context.
5. The callback filters irrelevant or malformed records.
6. The callback maps native fields into an osquery `Row` or a batch of rows.
7. The subscriber adds the rows to the event buffer.
8. SQL queries read buffered rows according to the subscriber's retention and capacity policy.

```mermaid
sequenceDiagram
    participant Source as "Linux Event Source"
    participant Publisher as "Linux Publisher"
    participant Subscriber as "Event Subscriber"
    participant Buffer as "Event Buffer"
    participant Query as "SQL Query"

    Source->>Publisher: Receive kernel or system event
    Publisher->>Publisher: Decode and group event records
    Publisher->>Subscriber: Invoke callback
    Subscriber->>Subscriber: Filter and normalize fields
    Subscriber->>Buffer: Add row or row batch
    Query->>Buffer: Read event table
    Buffer-->>Query: Return retained rows
```

## Hardware Events

### Registration And Input

`HardwareEventSubscriber` is registered as `hardware_events` and derives from `EventSubscriber<UdevEventPublisher>`. During initialization it subscribes to all udev actions by setting the subscription action to `UDEV_EVENT_ACTION_ALL`.

The callback receives a `udev_device` pointer and uses the publisher's property helper to read udev properties. The core component `udev_device` is the native device handle used for this extraction.

### Filtering

The callback intentionally suppresses noise before emitting a row:

- Events without a device type are ignored.
- Events without both a device node and driver are ignored.
- Device types included in the `hardware_disabled_types` flag are ignored. The default disabled type is `partition`.
- Events with neither a path nor a model are ignored because they cannot identify a useful device.

This filtering prevents generic or incomplete udev notifications from becoming durable table rows.

### Row Construction

The subscriber emits the following logical fields from the event context and udev properties:

| Field | Origin | Notes |
| --- | --- | --- |
| `type` | udev device type | Also used by the disabled-type filter. |
| `action` | udev action string | Represents the device action. |
| `path` | device node | May be empty when a model identifies the event. |
| `driver` | udev event context | Kernel driver associated with the event. |
| `model` | `ID_MODEL_FROM_DATABASE` | Database-derived model name. |
| `model_id` | `ID_MODEL_ID` | Converted to an integer. |
| `vendor` | `ID_VENDOR_FROM_DATABASE` | Database-derived vendor name. |
| `vendor_id` | `ID_VENDOR_ID` | Converted to an integer. |
| `serial` | `ID_SERIAL_SHORT` | Converted to an integer by the current implementation. |
| `revision` | `ID_REVISION` | Converted to an integer. |

The row is added only after all filters pass. The subscriber returns success for ignored events because filtering is normal operation, not an error.

```mermaid
flowchart TD
    UdevEvent["Udev Event"] --> TypeCheck{"Has Device Type?"}
    TypeCheck -->|"No"| Drop["Drop Event"]
    TypeCheck -->|"Yes"| IdentityCheck{"Has Path Or Driver?"}
    IdentityCheck -->|"No"| Drop
    IdentityCheck -->|"Yes"| DisabledCheck{"Type Disabled?"}
    DisabledCheck -->|"Yes"| Drop
    DisabledCheck -->|"No"| Properties["Read Udev Properties"]
    Properties --> IdentityData{"Has Path Or Model?"}
    IdentityData -->|"No"| Drop
    IdentityData -->|"Yes"| HardwareRow["Emit Hardware Row"]
```

## Process Events

### Registration And Feature Flags

`AuditProcessEventSubscriber` is registered as `process_events` and consumes `AuditEventPublisher` events. It is disabled unless `audit_allow_process_events` is enabled.

Two additional flags control optional audit rule families:

- `audit_allow_fork_process_events` permits fork, vfork, and clone monitoring rules.
- `audit_allow_kill_process_events` permits kill, tkill, and tgkill monitoring rules.

The subscriber itself processes successful audit syscall events for exec, process creation, and process termination signaling. The publisher and audit configuration determine which rules are installed.

### Supported Syscalls And Classification

The implementation maps these syscall families to names:

- Execution: `execve` and `execveat`.
- Process creation: `clone`, `fork`, and `vfork` where the platform exposes the architecture-specific constants.
- Signaling: `kill`, `tkill`, and `tgkill`.

Unknown syscall numbers are preserved as numeric strings when a symbolic name is unavailable. Failed syscalls are discarded. Non-syscall audit events are also discarded.

### Process Identity Handling

The subscriber derives parent and child process identifiers from architecture-specific audit fields:

- `fork` and `vfork` use the audit `pid` as the parent and `exit` as the new process identifier.
- `clone` uses `exit` for the new process and selects either `ppid` or `pid` as the parent depending on `CLONE_PARENT`.
- Other supported syscalls use `ppid` and `pid`.

Thread-only clones carrying `CLONE_THREAD` are skipped so the table represents process-level activity rather than every thread creation.

### Execution Rows

For execution events, the subscriber requires the current-working-directory, exec-argument, and first path audit records. It then derives:

- Working directory and reconstructed command line.
- Command-line size.
- Executable path.
- File mode and file ownership from the first path record.
- Process and audit identity fields such as uid, gid, auid, euid, fsuid, suid, egid, fsgid, and sgid.
- Parent process identifier, process identifier, syscall name, and uptime.

Audit path encoding is decoded before insertion. Arguments are concatenated in audit-field order, excluding the `argc` field.

### Signal And Process-Creation Rows

Signal rows include the caller's terminal, audit session, command name, and the target process's command name, session, and audit user identifier when an `AUDIT_OBJ_PID` record is present. Missing target records are tolerated and result in default values.

Process-creation rows include default owner identifiers because the relevant ownership data is not obtained from an `AUDIT_PATH` record in this branch.

### File Metadata Enrichment

After event-specific processing, each emitted row is passed to `stat()` using its path. When successful, the subscriber fills missing mode data and adds access, modification, change, and birth-time fields. Linux does not provide a portable birth time through this call, so `btime` is set to `0`.

If the path cannot be statted, the time fields are set to `0` and the event is still retained. This allows process activity to remain observable when the executable has already disappeared.

## Process File Events

### Responsibility

`ProcessFileEventSubscriber` tracks file activity associated with audit syscalls. Unlike the process subscriber, which primarily translates process lifecycle events, this subscriber maintains state across events so file descriptors and inodes can be resolved into paths.

The supplied header defines the state model and processing contract. Its implementation receives audit events, updates the tracking context, and emits rows for configured read and write activity.

### Tracking Context

`AuditdFimContext` combines two maps:

- `AuditdFimInodeMap` stores an inode descriptor containing whether the object is a file or folder and its path.
- `AuditdFimProcessMap` stores one `AuditdFimFdMap` per process.
- `AuditdFimFdMap` maps file descriptors to an inode and the last operation performed on that descriptor.
- `included_path_list` stores the configured paths included in file-integrity-monitoring events.

The process map supports process creation, descriptor duplication, process cloning, descriptor removal, and descriptor lookup. Time-based warning suppression prevents repeated warnings for unknown process identifiers or file descriptors from flooding logs.

### Syscall Aggregation

`AuditdFimSyscallContext` aggregates the records belonging to one syscall. It stores:

- Syscall category and numeric syscall identifier.
- Partial-record state.
- Working directory and executable path.
- Process and parent identifiers.
- User, group, effective, filesystem, and saved identity values.
- An indexed map of audit path records.
- Return value and mmap-specific descriptor and protection flags.
- Variant data describing either source/destination paths or I/O activity.

Supported syscall categories include link, symlink, unlink, rename, open, truncate, close, descriptor duplication, read, write, mmap, name-to-handle-at, and clone or fork.

### File Activity Data Types

`AuditdFimSrcDestData` models operations with two paths, such as link and rename. `AuditdFimIOData` models open, truncating open, read, write, close, and unlink operations and records whether the operation changed state.

The `SyscallData` variant allows one normalized syscall context to carry the appropriate representation without losing the distinction between path-moving operations and file-descriptor I/O.

### Processing Contract

The subscriber exposes these operations:

- `init()` registers the audit subscription.
- `configure()` applies the user's included-path and event configuration.
- `Callback()` receives publisher batches.
- `ProcessEvents()` updates the file descriptor and inode context and returns emitted rows.
- `GetSyscallSet()` describes the audit syscall set that can be handled.

Because state is accumulated across callbacks, correctness depends on preserving descriptor and inode relationships across open, close, duplicate, clone, rename, and unlink events.

```mermaid
flowchart TD
    AuditBatch["Audit Event Batch"] --> Aggregate["Aggregate Syscall Records"]
    Aggregate --> Inodes["Update Inode Map"]
    Aggregate --> Descriptors["Update Process FD Maps"]
    Descriptors --> Resolve["Resolve Descriptor To Path"]
    Inodes --> Resolve
    Resolve --> Filter["Apply Included Paths"]
    Filter --> FileRows["Emit File Event Rows"]
```

## Syslog Events

`SyslogEventSubscriber` is registered as `syslog_events` and consumes `SyslogEventPublisher` events. Its callback performs minimal transformation by copying the publisher's field map into a row.

The subscriber customizes event retention through two flags:

- `syslog_events_expiry` controls how long results remain available. The default is 30 days.
- `syslog_events_max` limits buffered events per type. The default is 100,000.

The subscriber therefore acts as a direct adapter: parsing belongs to `SyslogEventPublisher`, while buffering policy belongs to the subscriber and shared event framework.

## User Events

### Registration And Enablement

`UserEventSubscriber` is registered as `user_events` and consumes `AuditEventPublisher` events. It is disabled unless `audit_allow_user_events` is enabled.

The callback batches all rows derived from the incoming audit-event collection. This preserves the publisher's event grouping and avoids inserting each audit record independently.

### Record Mapping

Only events classified as `AuditEvent::Type::UserEvent` are processed. Each record becomes a row containing:

- System uptime.
- Native audit record type.
- User, process, and audit-user identifiers.
- Terminal information.
- Source address from the audit `addr` field.
- Decoded executable path from the audit `exe` field.
- The audit message with its leading marker removed when present.

Records of other audit event types are ignored. Missing fields are represented by empty strings rather than causing the whole batch to fail.

## Configuration And Operational Controls

| Control | Subscriber | Effect |
| --- | --- | --- |
| `hardware_disabled_types` | Hardware | Suppresses selected udev device types; defaults to `partition`. |
| `audit_allow_process_events` | Process | Enables process audit subscription. |
| `audit_allow_fork_process_events` | Process and audit rule setup | Enables fork, vfork, and clone monitoring rules. |
| `audit_allow_kill_process_events` | Process and audit rule setup | Enables kill, tkill, and tgkill monitoring rules. |
| `syslog_events_expiry` | Syslog | Sets buffered-result expiry; defaults to 30 days. |
| `syslog_events_max` | Syslog | Sets the maximum buffered events per type; defaults to 100,000. |
| `audit_allow_user_events` | User | Enables user audit subscription. |

The process-file subscriber additionally applies its path configuration through `configure()` and stores the resulting paths in `AuditdFimContext::included_path_list`.

## Error Handling And Data Quality

The module treats malformed or incomplete operating-system data conservatively:

- Irrelevant events are ignored with a successful status.
- Missing audit records required for a specific event shape cause that event to be skipped, while other events in the batch can continue.
- Missing optional records use defaults.
- Failed filesystem metadata enrichment does not remove an otherwise valid process event.
- Unknown syscall numbers remain queryable as numeric values.
- Unsupported or disabled subscribers report a non-success initialization status so the event framework can leave them inactive.

## Component Responsibilities

| Component | Responsibility |
| --- | --- |
| `HardwareEventSubscriber` | Filters and emits udev hardware rows. |
| `udev_device` | Native udev device handle used to retrieve properties. |
| `AuditProcessEventSubscriber` | Converts successful audit process syscalls into process-event rows. |
| `stat` | Native filesystem metadata structure used during process-row enrichment. |
| `AuditdFimContext` | Holds configured paths and persistent file-tracking state. |
| `AuditdFimInodeDescriptor` | Associates an inode with a file or folder path. |
| `AuditdFimFdDescriptor` | Associates a process file descriptor with an inode and operation. |
| `AuditdFimSyscallContext` | Aggregates audit records for one file-related syscall. |
| `SyslogEventSubscriber` | Copies parsed syslog publisher fields into event rows. |
| `UserEventSubscriber` | Converts audit user records into batched rows. |

## Integration With The Osquery Runtime

The module depends on shared osquery facilities rather than implementing a standalone event loop:

- The events subsystem provides `EventSubscriber`, publisher contexts, subscriptions, callbacks, and buffering.
- The Linux events implementation provides udev, audit, and syslog publishers.
- The core tables subsystem provides `Row` and conversion helpers such as integer and big-integer values.
- The filesystem subsystem supplies metadata access and permission formatting for process events.
- The registry registers each subscriber under an event-subscriber name.
- Logging is used for malformed records, missing metadata, and suppressed tracking anomalies.

At runtime, the module is therefore the platform-specific table adapter between Linux event publishers and osquery's SQL-visible event buffers. It does not publish packages or define a separate service boundary; its behavior is activated when the corresponding event subscribers and their feature flags are enabled.

## Summary

Osquery Tables Events Linux provides five complementary event views:

1. Hardware changes from udev.
2. Process execution, creation, and signaling from audit syscalls.
3. File activity reconstructed from audit records, inode state, and per-process descriptor state.
4. Parsed syslog messages with configurable retention and capacity.
5. Audit user events with normalized identity, address, executable, and message fields.

Together, these subscribers turn heterogeneous Linux event streams into consistent, buffered osquery rows while preserving the source-specific details needed for device, process, file, logging, and user-event investigation.
