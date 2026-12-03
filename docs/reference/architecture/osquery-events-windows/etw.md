# Event Tracing for Windows

The Event Tracing for Windows module provides the Windows Event Tracing for Windows integration used by osquery's Windows event subsystem. It owns the event data model, kernel and user trace-session adapters, and publisher-specific processing for process and DNS events.

The module converts raw ETW records into typed osquery events. Kernel and user sessions receive provider records through krabs, lightweight pre-processors identify and decode supported records, and publisher post-processors enrich the decoded payload before delivering it to subscribers.

## Scope and Responsibilities

The Etw module is responsible for:

- Maintaining independent kernel-mode and user-mode ETW sessions.
- Validating and enabling configured kernel and user providers.
- Representing process-start, process-stop, and DNS-request payloads.
- Normalizing common event metadata such as event type and timestamps.
- Supporting process and DNS event publishers through osquery's event-publisher interfaces.
- Aggregating information that may arrive across multiple ETW records, including process image paths and process-start metadata.
- Coordinating session shutdown, provider changes, and trace-buffer configuration.

The module does not expose a standalone command-line interface. It is an internal Windows event source consumed by the surrounding Windows events subsystem.

## Architecture Overview

```mermaid
flowchart TD
    OS["Windows ETW"] --> Kernel["Kernel ETW Session"]
    OS --> User["User ETW Session"]
    Kernel --> KProvider["Kernel Providers"]
    User --> UProvider["User Providers"]
    KProvider --> Pre["Provider Pre-Processor"]
    UProvider --> Pre
    Pre --> Event["EtwEventData"]
    Event --> Process["EtwPublisherProcesses"]
    Event --> Dns["EtwPublisherDNS"]
    Process --> Subscribers["Event Subscribers"]
    Dns --> Subscribers
```

The kernel session is implemented by `KernelEtwSessionRunnable` in `etw_kernel_session.cpp`. The user session is implemented by `UserEtwSessionRunnable` in `etw_user_session.cpp`. Both sessions use the shared provider configuration abstraction and register callbacks that eventually produce `EtwEventData`.

## Component Map

| Component | Role |
|---|---|
| `etw_data_event.h` | Defines headers, typed payloads, event types, and the variant-based event envelope. |
| `etw_kernel_session.cpp` | Creates and manages the kernel trace session and enables supported kernel providers. |
| `etw_user_session.cpp` | Creates and manages the user trace session and enables named user providers. |
| `etw_publisher_processes.h` | Declares the process publisher, its subscription contexts, event filtering, and aggregation helpers. |
| `etw_publisher_dns.h` | Declares the DNS publisher, its subscription contexts, and DNS enrichment state. |

The implementation also relies on the ETW provider configuration and publisher base abstractions included by the headers. Those abstractions supply provider names, filters, callbacks, and common event-publisher behavior.

## Event Data Model

### Event Envelope

`EtwEventData` combines an `EtwHeaderData` value with an `EtwPayloadVariant` value. The header is always present, while the payload is one of the supported shared-pointer payload types or `std::monostate` when no typed payload is available.

```mermaid
classDiagram
    class EtwEventData {
        +EtwHeaderData Header
        +EtwPayloadVariant Payload
    }
    class EtwHeaderData {
        +EVENT_HEADER RawHeader
        +EtwEventType Type
        +string TypeInfo
        +ULONGLONG WinTimestamp
        +LONGLONG UnixTimestamp
    }
    class EtwProcessStartData {
        +uint32 ProcessId
        +uint32 ParentProcessId
        +FILETIME CreateTime
        +uint32 SessionId
        +uint32 Flags
        +string ImageName
        +string Cmdline
        +string MandatoryLabelSid
        +string UserSid
        +string UserName
        +uint32 TokenElevationType
        +string TokenElevationTypeInfo
        +uint32 TokenIsElevated
        +uint64 ProcessSequenceNumber
        +uint64 ParentProcessSequenceNumber
        +bool KernelDataReady
        +bool UserDataReady
    }
    class EtwProcessStopData {
        +uint32 ProcessId
        +uint32 ParentProcessId
        +int32 ExitCode
        +uint32 Flags
        +string ImageName
        +uint32 SessionId
        +string Cmdline
        +string UserSid
        +string UserName
    }
    class EtwDnsRequestData {
        +uint32 ProcessId
        +string ProcessImagePath
        +string QueryName
        +uint32 QueryType
        +string QueryTypeString
        +uint32 QueryStatus
        +string QueryResults
        +string UserSid
        +string UserName
    }
    EtwEventData --> EtwHeaderData
    EtwEventData --> EtwProcessStartData
    EtwEventData --> EtwProcessStopData
    EtwEventData --> EtwDnsRequestData
```

### Header and Event Types

`EtwHeaderData` preserves the raw Windows `EVENT_HEADER` and adds osquery-level classification:

- `RawHeader` retains the source ETW header.
- `Type` identifies `Invalid`, `ProcessStart`, `ProcessStop`, or `DnsRequest`.
- `TypeInfo` carries a string description associated with the event.
- `WinTimestamp` stores the Windows timestamp representation.
- `UnixTimestamp` stores the Unix timestamp representation.

The string map uses `ProcessStart`, `ProcessStop`, and `DnsRequests` for the supported event kinds. The invalid value is represented as `Invalid`.

### Process Start Payload

`EtwProcessStartData` models process creation and combines process identity, ancestry, security, and command-line information. In addition to the process and parent IDs, it records the session, creation time, image name, command line, user identity, token elevation state, and process sequence numbers.

The `KernelDataReady` and `UserDataReady` flags indicate whether the corresponding portions of a process-start record have been gathered. These fields support aggregation when kernel and user ETW records provide complementary details.

### Process Stop Payload

`EtwProcessStopData` models process termination. It includes the process and parent IDs, exit code, process metadata, session ID, command line, and user identity. Unlike the process-start payload, it does not contain token elevation or sequence-number fields.

### DNS Request Payload

`EtwDnsRequestData` models a DNS operation and associates it with the initiating process. It includes the process ID and image path, query name and numeric type, a string representation of the query type, query status, query results, and the requesting user's SID and name.

## Trace Sessions

### Kernel Session

`KernelEtwSessionRunnable` manages a `krabs::kernel_trace` instance.

Supported kernel provider types are selected from `EtwProviderConfig::EtwKernelProviderType`:

- File I/O.
- Image load.
- Network TCP/IP.
- Process.
- Registry.
- Object manager.

`addProvider` validates the configuration, verifies that the trace session exists, constructs the matching krabs kernel provider, registers its pre-processor callback, pauses the session, enables the provider, and resumes event processing. Unsupported provider types and missing sessions return failure statuses.

The session is initialized with a name and with the following hidden flags:

- `etw_kernel_trace_buffer_size`.
- `etw_kernel_trace_minimum_buffers`.
- `etw_kernel_trace_maximum_buffers`.
- `etw_kernel_trace_flush_timer`.

Before creating a new kernel trace object, the implementation makes a best-effort attempt to stop an existing session with the same name. A non-success result is logged unless Windows reports that the WMI instance does not exist.

### User Session

`UserEtwSessionRunnable` manages a `krabs::user_trace` instance. A user provider is constructed from the provider name in `EtwProviderConfig`. Optional all-bit, any-bit, level, and trace-flag filters are applied before the pre-processor callback is registered.

Provider changes use the same pause, enable, and resume sequence as the kernel session. The user session uses these hidden flags:

- `etw_userspace_trace_buffer_size`.
- `etw_userspace_trace_minimum_buffers`.
- `etw_userspace_trace_maximum_buffers`.
- `etw_userspace_trace_flush_timer`.

As with the kernel session, initialization first attempts to stop an existing session with the requested name. The destructor stops the trace, releases the trace object, and clears the retained provider references.

### Session Lifecycle

```mermaid
sequenceDiagram
    participant Owner as Session Owner
    participant Runnable as ETW Runnable
    participant Trace as krabs Trace
    participant Provider as ETW Provider

    Owner->>Runnable: Construct with session name
    Runnable->>Runnable: Stop any existing session with that name
    Runnable->>Trace: Create kernel or user trace
    Runnable->>Trace: Apply buffer and flush properties
    Owner->>Runnable: addProvider(configuration)
    Runnable->>Runnable: Validate configuration
    Runnable->>Trace: Stop trace temporarily
    Runnable->>Provider: Create and configure provider
    Runnable->>Trace: Enable provider
    Runnable->>Trace: Resume trace processing
    Owner->>Runnable: start()
    Runnable->>Trace: Start and consume records
    Owner->>Runnable: stop()
    Runnable->>Trace: Stop trace
```

`start` runs until `stop` sets the end flag. After each trace run returns, the runnable marks the session as stopped and waits on its condition variable unless shutdown has been requested. `pause` stops the trace and waits until the running loop reports that it has stopped; `resume` wakes the waiting loop.

## Publisher Processing

### Process Publisher

`EtwPublisherProcesses` registers as `etw_process_publisher` and publishes `EtwProcessEventContext` values. Each context contains an `EtwEventDataRef`. Subscribers use `EtwProcEventSubContext` to describe their subscription.

The publisher declares support for process-start and process-stop IDs and tracks supported user and kernel event versions. Its pre-processor is the low-latency entry point for raw ETW records. Its post-processor performs enrichment and dispatch preparation.

The process publisher maintains two caches:

- `processStartAggregationCache_` stores process-start payloads by a composed key while kernel and user data are combined.
- `processImageCache_` stores process image paths by a composed key for later enrichment.

The helper methods indicate the principal processing stages:

- `isSupportedEvent` rejects records outside the supported event set.
- Kernel and user-specific predicates distinguish supported record families and versions.
- `getComposedKey` creates the cache key from two 64-bit values.
- `updateTokenInfo` translates token elevation information into a descriptive field.
- `updateImagePath` resolves or adds the process image path.
- `cleanOldAggregationCacheEntries` bounds stale aggregation state.

```mermaid
flowchart TD
    RawProcess["Raw Process ETW Record"] --> Filter["Check Supported Event and Version"]
    Filter -->|"Unsupported"| Drop["Ignore Record"]
    Filter -->|"Supported"| Decode["Decode Process Payload"]
    Decode --> Aggregate["Aggregate Kernel and User Data"]
    Aggregate --> Enrich["Update Token and Image Information"]
    Enrich --> Cleanup["Clean Old Cache Entries"]
    Cleanup --> Dispatch["Dispatch Process Event Context"]
```

### DNS Publisher

`EtwPublisherDNS` registers as `etw_dns_publisher` and publishes `EtwDNSEventContext` values. Each context carries an `EtwEventDataRef`, while `EtwDNSEventSubContext` represents subscription details.

The publisher supports DNS start and stop IDs and records supported user and kernel DNS event versions. Its post-processing state includes:

- `hardVolumeDrives_`, which maps volume-related strings used while enriching process or DNS context.
- `usernamesBySIDs_`, which maps user SIDs to names.

The DNS publisher therefore acts as both a decoder and an enrichment stage: it receives a typed DNS request, associates it with process and user information, and dispatches the resulting event to subscribers.

```mermaid
flowchart TD
    RawDns["Raw DNS ETW Record"] --> DnsPre["DNS Provider Pre-Processor"]
    DnsPre --> DnsData["EtwDnsRequestData"]
    DnsData --> Volume["Resolve Volume and Process Context"]
    Volume --> User["Resolve User Name from SID"]
    User --> DnsDispatch["Dispatch DNS Event Context"]
```

## End-to-End Data Flow

```mermaid
flowchart LR
    KernelSource["Kernel ETW Source"] --> KernelSession["Kernel Session"]
    UserSource["User ETW Source"] --> UserSession["User Session"]
    KernelSession --> Callback["Registered Pre-Processor"]
    UserSession --> Callback
    Callback --> Header["EtwHeaderData"]
    Callback --> Payload["Typed Payload Variant"]
    Header --> Envelope["EtwEventData"]
    Payload --> Envelope
    Envelope --> ProcessPublisher["Process Publisher"]
    Envelope --> DnsPublisher["DNS Publisher"]
    ProcessPublisher --> ProcessContext["EtwProcessEventContext"]
    DnsPublisher --> DnsContext["EtwDNSEventContext"]
    ProcessContext --> EventSubscribers["Subscribers"]
    DnsContext --> EventSubscribers
```

The exact publisher selected depends on the event classification and provider configuration. The event envelope is shared so that session adapters and provider callbacks do not need to know subscriber-specific context types.

## Error Handling and Shutdown

The session adapters use `Status` for provider-setup validation and failures. Typical failure cases include invalid provider configuration, an uninitialized trace session, an unsupported kernel provider type, or failure to construct a provider object.

Shutdown is deliberately idempotent at the session-adapter level: `stop` requests termination and stops the krabs trace if it exists, while destructors call `stop` before releasing session objects. Existing Windows sessions are stopped on initialization so stale sessions do not prevent a fresh session from being created.

The kernel initializer logs an error when given an empty session name. The user initializer returns without creating a session for an empty name. Control-trace failures are logged as warnings except for the expected "instance not found" result.

## Concurrency and Reconfiguration

Session execution and provider reconfiguration are coordinated with a mutex, condition variable, and state flags:

- `start` holds the runnable lock while managing the trace loop and waiting for resume signals.
- `pause` stops the trace and waits for the trace loop to mark itself stopped.
- `resume` signals the condition variable after a provider has been enabled.
- `stop` sets the termination flag and stops the underlying trace.

This design permits providers to be added without leaving the trace running while its provider list is modified. It also ensures that the trace loop can be restarted after a provider is enabled.

## Operational Considerations

- ETW event support is version-sensitive. The process and DNS publishers explicitly enumerate supported user and kernel event versions.
- Process information can be split between kernel and user records, so process-start events may remain in an aggregation cache until the required data is available.
- Trace-buffer flags are hidden configuration controls and apply separately to kernel and user sessions.
- Provider pre-processors should remain lightweight because they are invoked from the event-arrival path.
- Post-processors are the appropriate place for enrichment, aggregation, cache maintenance, and subscriber dispatch.
- The module is Windows-specific because its data structures and session adapters use Windows ETW types such as `EVENT_HEADER`, `EVENT_RECORD`, `FILETIME`, and `EVENT_TRACE_PROPERTIES`.

## Source Components

The primary source files for this module are:

- `osquery/events/windows/etw/etw_data_event.h`
- `osquery/events/windows/etw/etw_kernel_session.cpp`
- `osquery/events/windows/etw/etw_publisher_dns.h`
- `osquery/events/windows/etw/etw_publisher_processes.h`
- `osquery/events/windows/etw/etw_user_session.cpp`
