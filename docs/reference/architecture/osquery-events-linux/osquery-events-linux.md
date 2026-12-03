# Osquery Events Linux

The Osquery Events Linux module provides Linux event publishers for process, file, socket, security, hardware, and syslog activity. It integrates kernel event sources with osquery's event-publisher framework and emits normalized event contexts to subscribers such as event tables.

The module has two complementary tracing paths:

- **Audit Netlink** consumes Linux audit records and assembles security and syscall events.
- **BPF tracing** observes selected syscalls and maintains a live process and file-descriptor model.

It also provides publishers backed by `inotify`, `udev`, and an rsyslog FIFO. The implementation is platform-specific and depends on Linux kernel interfaces, libaudit, libudev, procfs, and the shared osquery events framework.

## Scope and Responsibilities

Osquery Events Linux is responsible for:

1. Opening and supervising Linux kernel event interfaces.
2. Translating native records into osquery event contexts.
3. Correlating multi-record audit messages into logical events.
4. Maintaining process, working-directory, file-descriptor, and socket state for BPF events.
5. Applying subscription filters, file-path exclusions, and publisher flags.
6. Throttling ingestion when readers or consumers fall behind.
7. Releasing handles, watches, audit rules, and other resources during teardown.

The module does not define the SQL event tables themselves. Those consumers are provided by the Linux event-table layer and subscribe to these publishers.

## Architecture Overview

```mermaid
flowchart LR
    Kernel["Linux kernel event sources"] --> Audit["Audit Netlink"]
    Kernel --> Bpf["BPF syscall tracing"]
    Kernel --> Inotify["inotify filesystem watches"]
    Kernel --> Udev["udev monitor"]
    Rsyslog["rsyslog JSON FIFO"] --> Syslog["Syslog publisher"]
    Audit --> AuditPublisher["Audit event publisher"]
    Bpf --> State["Process and socket state tracker"]
    State --> BpfPublisher["BPF event publisher"]
    Inotify --> EventFactory["osquery event publisher framework"]
    Udev --> EventFactory
    Syslog --> EventFactory
    AuditPublisher --> EventFactory
    BpfPublisher --> EventFactory
    EventFactory --> Subscribers["Event subscribers and Linux event tables"]
```

## Event Sources

### Audit Netlink

`auditdnetlink.h` and `auditdnetlink.cpp` implement a reader, parser, and façade around the Linux audit netlink socket.

The reader:

- Opens an audit netlink handle and associates it with the osquery process.
- Detects whether the audit subsystem is disabled, mutable, immutable, or unavailable.
- Optionally enables the audit subsystem and installs syscall rules selected by flags.
- Polls the socket, validates netlink messages, and queues raw `audit_reply` records.
- Reacquires the handle if ownership changes or a read/status request fails.
- Removes rules and restores audit defaults during shutdown when osquery configured them.

The parser adjusts native message pointers, filters control records, and converts messages into `AuditEventRecord` values. Each record contains a type, timestamp, audit identifier, parsed fields, and optional raw data. SELinux and AppArmor records retain raw text because their formats do not always follow ordinary audit key-value syntax. `DecodeAuditPathValues` handles quoted and hexadecimal path values.

The reader and parser communicate through `AuditdContext`, which contains synchronized input and output queues, condition variables, ownership-reset state, and backlog counters. Both stages throttle themselves at a threshold of 4096 records and report possible event loss if kernel-side reading cannot keep up.

### Audit Event Publisher

`auditeventpublisher.h` defines the logical event model used after audit records have been collected. `AuditEvent` supports user, syscall, SELinux, AppArmor, and seccomp event types. Variant payloads capture syscall identity and credentials, user event identifiers, AppArmor fields, and seccomp fields.

`AuditEventPublisher::ProcessEvents` correlates records sharing an audit identifier, extracts record-specific fields, and emits event contexts. The publisher uses `AuditTraceContext` for records that arrive as multiple related messages. Helper functions provide typed field extraction, quote removal, row copying, and seccomp parsing.

Relevant controls include audit configuration, process, fork, kill, socket, file-integrity, user, SELinux, AppArmor, and seccomp enablement flags. Backlog size and wait behavior are passed to the audit API. The `audit_persist`, `audit_force_reconfigure`, and `audit_force_unconfigure` options control ownership and rule lifecycle behavior.

### BPF Syscall Tracing

The BPF publisher is an optional alternative path for process and socket activity. It is enabled with `enable_bpf_events` and builds function tracers for syscall tracepoints, with kprobes used where required by the tracer configuration.

The configured syscall families include:

- Process creation and execution: `fork`, `vfork`, `clone`, `execve`, and `execveat`.
- File-descriptor lifecycle: `close`, `dup`, `dup2`, `dup3`, and selected `fcntl` operations.
- File access: `creat`, `mknod`, `mknodat`, `open`, `openat`, `openat2`, `name_to_handle_at`, and `open_by_handle_at`.
- Working directories: `chdir` and `fchdir`.
- Networking: `socket`, `connect`, `accept`, `accept4`, `bind`, and `listen`.

`BPFEventPublisher` creates perf-event storage and readers, installs event handlers, drains events in timestamp order, and sends state-tracker output to subscribers. Optional syscalls are skipped when unsupported by a particular kernel or architecture. BPF memory locking is configured once through `configureBPFMemoryLimits`, which raises `RLIMIT_MEMLOCK` to support map and perf-buffer allocation.

The publisher delays processing until events are sufficiently old relative to system uptime. This provides ordering slack for related syscall observations. It periodically reports probe errors and restarts the state tracker according to `bpf_state_tracker_reset_time`.

### Process and Socket State Tracking

`ISystemStateTracker` defines the state model used by BPF. `SystemStateTracker` starts with a procfs snapshot and incrementally applies syscall observations. Its process contexts contain:

- Parent process identifier, executable path, arguments, and current working directory.
- A file-descriptor map containing file paths or socket metadata.
- Close-on-exec state used to model descriptor inheritance.

Fork events copy the parent context. Exec events update the executable and argument list and remove descriptors marked close-on-exec. Open, duplicate, and close operations update the descriptor map. Socket operations populate domain, type, protocol, local endpoint, and remote endpoint data. Unix, IPv4, IPv6, and netlink socket address formats are decoded by dedicated parsers.

The tracker also remembers opaque file handles from `name_to_handle_at` so that a later `open_by_handle_at` can be associated with a path. It bounds this cache at 512 entries. Process contexts are periodically removed when their process identifiers no longer exist in `/proc`.

`IProcessContextFactory` supplies the initial and on-demand procfs snapshots. `Filesystem` abstracts safe descriptor-based file operations, directory enumeration, link reads, and existence checks used by the tracker.

### inotify Filesystem Events

The inotify publisher maps Linux watch masks to stable action names such as `CREATED`, `UPDATED`, `DELETED`, `OPENED`, and `MOVED_TO`. It supports direct paths, recursive directories, wildcard expansion, action masks, and configured exclusions.

Subscriptions retain watch-to-path mappings so native events can be converted into `INotifyEventContext` values. New directories created below recursive watches receive additional watches. Removed or moved paths are cleaned up, and queue overflow increases the read buffer or emits a diagnostic. The publisher deduplicates equivalent subscriptions and safely tears down its descriptor and scratch buffer.

### udev Hardware Events

The udev publisher creates a libudev context and netlink monitor, polls the monitor descriptor, and converts each device into a `UdevEventContext`. It exposes the action, subsystem, device node, device type, and driver. Subscribers may match add, remove, change, or all actions, as well as subsystem, node, type, and driver values.

The publisher provides `getValue` and `getAttr` helpers for reading udev properties and system attributes. Resource access is protected during setup, polling, and teardown.

### Syslog Ingestion

The syslog publisher receives rsyslog records through a named FIFO, by default `/var/osquery/syslog_pipe`. It creates the FIFO when needed, applies mode `0460`, optionally assigns the `syslog` group, and takes an exclusive lock so that only one osquery process consumes the stream.

`NonBlockingFStream` performs non-blocking line assembly with an internal buffer. Each CSV record is parsed into the fields `time`, `host`, `severity`, `facility`, `tag`, and `message`. The timestamp is exposed as `datetime`, and a trailing colon is removed from the tag. A per-run rate limit prevents a large backlog from monopolizing the publisher. Repeated parse failures stop the publisher after the configured error threshold.

## Data Flow

```mermaid
flowchart TD
    Raw["Native Linux record"] --> Validate["Validate and normalize"]
    Validate --> Queue["Thread-safe input queue"]
    Queue --> Parse["Parse or decode fields"]
    Parse --> Correlate["Correlate related records"]
    Correlate --> Context["Create event context"]
    Context --> Match["Apply subscription matching"]
    Match --> Fire["Publish to subscribers"]
```

For BPF, the path differs after decoding:

```mermaid
flowchart TD
    Trace["BPF syscall event"] --> Handler["Syscall-specific handler"]
    Handler --> Tracker["Update process and descriptor state"]
    Tracker --> Logical["Create logical process or socket event"]
    Logical --> Batch["Drain event list"]
    Batch --> Publish["Fire BPF event context"]
```

## Concurrency and Backpressure

Audit ingestion uses separate reader and parser services. The reader owns the netlink handle and appends raw records under `unprocessed_records_mutex`. The parser consumes batches, creates logical records, and appends them under `processed_events_mutex`. Condition variables avoid busy waiting.

The audit reader pauses when raw-record backlog exceeds 4096 entries. The parser pauses when processed events exceed the same threshold. A one-second wait in `AuditdNetlink::getEvents` lets consumers receive events without polling aggressively.

BPF uses a perf-event reader callback, a timestamp-ordered event queue, and a state tracker event list. inotify, udev, and syslog use bounded polling or per-run limits. These controls reduce memory growth but cannot guarantee lossless delivery when the kernel queue or publisher buffers overflow; diagnostics identify the main loss conditions.

## Configuration and Operational Considerations

- Audit publishers require appropriate Linux audit permissions. Mutable audit configuration generally requires root; immutable audit mode prevents osquery from changing rules.
- Audit rule changes are conditional on the corresponding `audit_allow_*` flags. When osquery owns configuration, teardown attempts to restore the prior service behavior.
- BPF requires kernel support for the selected probes and sufficient locked memory. Unsupported optional syscalls are tolerated, while failure of required probes prevents initialization.
- File events require `enable_file_events` and valid paths. Recursive and wildcard subscriptions can create many kernel watches.
- Syslog requires an rsyslog configuration that writes the expected CSV representation to the configured FIFO and permissions that allow rsyslog to write.
- udev events require a functioning libudev monitor and appropriate device metadata.

## Failure Handling

The module returns explicit `Status` failures when publishers cannot initialize, native descriptors fail, probes cannot load, or parsing repeatedly fails. Audit handle errors trigger reacquisition; audit ownership changes are detected through status messages. Malformed audit records are discarded rather than published. BPF probe failures are tracked and periodically reported, and state-tracker restart failures are logged. inotify overflow and syslog parse errors are rate-limited or bounded to avoid uncontrolled logging.

## Component Inventory

The principal implementation units are:

| Area | Implementation | Primary responsibility |
| --- | --- | --- |
| Audit transport | `auditdnetlink.h`, `auditdnetlink.cpp` | Netlink ownership, rules, reading, parsing, throttling |
| Audit normalization | `auditeventpublisher.h` | Logical audit event aggregation and payload extraction |
| BPF transport | `bpf/bpfeventpublisher.h`, `bpf/bpfeventpublisher.cpp` | Probe setup, perf-event consumption, syscall dispatch |
| BPF state | `bpf/isystemstatetracker.h`, `bpf/systemstatetracker.h`, `bpf/systemstatetracker.cpp` | Process, descriptor, socket, and file-handle state |
| Procfs and filesystem support | `bpf/iprocesscontextfactory.h`, `bpf/filesystem.cpp` | Initial snapshots and descriptor-based filesystem operations |
| File events | `inotify.h`, `inotify.cpp` | Path watches, recursion, masks, exclusions, overflow handling |
| Hardware events | `udev.h`, `udev.cpp` | Device monitor lifecycle and subscription matching |
| Syslog | `syslog.h`, `syslog.cpp` | FIFO locking, non-blocking reads, CSV normalization |

## Relationship to Other Osquery Layers

The shared osquery events framework supplies `EventPublisher`, `EventContext`, `SubscriptionContext`, and publisher registration. Linux event tables and other subscribers consume the contexts produced here. Configuration and event subscription parsing are provided by the shared configuration and plugin layers. The module therefore acts as an operating-system adapter: it translates Linux-native activity into the common event model without owning the final SQL schema.

## Source Scope

This documentation is based on the supplied core components under `osquery/events/linux/`, including the audit netlink, audit publisher, BPF, inotify, syslog, and udev implementations. Generated third-party headers and platform-specific library internals are treated as implementation dependencies rather than independently documented APIs.
