# Osquery Events Darwin

## Purpose

The Osquery Events Darwin module provides macOS-specific event publishers and event-context models. It adapts native Darwin notification facilities into osquery's event-publisher and event-subscriber model so that higher-level tables and subscribers can consume disk, filesystem, device, process, audit, user-interaction, and network-reachability activity.

The module is a platform adapter rather than a standalone query surface. It owns the native callbacks, run loops, audit-pipe polling, subscription matching, lifecycle management, and conversion of operating-system records into `EventContext` objects. The Darwin event tables consume those publishers through the shared event framework.

## Scope and Platform Boundaries

The implementation is compiled for macOS and uses the following native frameworks and interfaces:

- Disk Arbitration for disk appearance and disappearance.
- EndpointSecurity, available from macOS 10.15, for process and file events.
- FSEvents for filesystem notifications.
- IOKit for device attach and detach notifications.
- OpenBSM and `/dev/auditpipe` for audit events.
- Application Services event taps for user-interaction events.
- SystemConfiguration reachability callbacks for hostname and address changes.

The module also uses shared osquery event abstractions from the Osquery Events module. The Osquery Events Darwin module does not publish a package or service according to the available ecosystem facts; it is an internal platform component of the `flamingo-stack/osquery` repository.

## Architecture Overview

Each publisher has a subscription context describing what a consumer wants and an event context containing the normalized data emitted by the native API. Publishers register with the event registry and either run a dedicated Core Foundation loop, poll a file descriptor, or receive asynchronous native callbacks.

```mermaid
flowchart TD
    Config["Event configuration"] --> Registry["Event publisher registry"]
    Registry --> Publishers["Darwin event publishers"]
    Publishers --> Native["macOS notification APIs"]
    Native --> Contexts["Event contexts"]
    Contexts --> Matching["Subscription matching"]
    Matching --> Subscribers["Event subscribers"]
    Subscribers --> Tables["Darwin event tables"]

    subgraph publisher_set["Darwin Publisher Set"]
        Disk["Disk Arbitration"]
        Endpoint["EndpointSecurity"]
        Files["FSEvents"]
        Device["IOKit"]
        Audit["OpenBSM auditpipe"]
        Taps["Event taps"]
        Network["SCNetwork reachability"]
    end

    Publishers --> publisher_set
```

## Event Lifecycle

The common lifecycle is supplied by the shared event framework. A publisher creates or receives a subscription context, configures its native source, translates a native notification into an event context, applies `shouldFire` matching, and dispatches the event to subscribers. Configuration changes generally stop the source, rebuild native registrations, and restart the source.

```mermaid
sequenceDiagram
    participant Config as "Configuration"
    participant Publisher as "Darwin publisher"
    participant Native as "macOS API"
    participant Context as "Event context"
    participant Subscriber as "Event subscriber"

    Config->>Publisher: Create subscription
    Publisher->>Native: Register callback or polling source
    Native-->>Publisher: Native notification
    Publisher->>Context: Normalize event data
    Publisher->>Publisher: Apply subscription matching
    Publisher->>Subscriber: Dispatch matching event
    Config->>Publisher: Reconfigure or tear down
    Publisher->>Native: Stop and release source
```

## Publisher Families

### Disk Arbitration

`DiskArbitrationEventPublisher` is registered as `diskarbitration` and listens for disk appearance and disappearance callbacks. `DiskArbitrationSubscriptionContext` contains the `physical_disks` selector, which allows a subscription to limit events to physical disks rather than virtual disk images. `DiskArbitrationEventContext` carries the normalized disk action and storage metadata, including:

- Device and mount paths.
- Disk name, device identifier, UUID, size, and media name.
- Ejectable, mountable, and writable properties.
- Content type, vendor, and filesystem.
- Disk appearance time and an optional checksum.

The publisher owns a Disk Arbitration session and a Core Foundation run loop. Property extraction and UDIF checksum extraction are kept behind private helper functions so the callback can construct an event context without exposing native Core Foundation dictionaries to subscribers.

### EndpointSecurity Process Events

`EndpointSecurityPublisher` is registered as `endpointsecurity` and models process-oriented EndpointSecurity notifications. It is available only on macOS 10.15 and later. `EndpointSecuritySubscriptionContext` stores the requested EndpointSecurity event types and an optional row list used by subscribers. `EndpointSecurityEventContext` captures process identity and execution metadata, including:

- Event type, EndpointSecurity version, sequence numbers, and global sequence numbers.
- Process, parent, original-parent, session, and responsible-process identifiers.
- Executable path, current working directory, user and effective credentials, and username.
- Signing identifier, team identifier, code-directory hash, platform-binary state, and code-signing flags.
- Argument and environment counts and serialized values for execution events.
- Child process identifiers for fork events and exit codes for exit events.

The publisher creates and tears down an EndpointSecurity client. `handleMessage` is the native message entry point, while `shouldFire` limits delivery to the requested event types. `ESProcessEventSubscriber` converts matching process contexts into subscriber output.

### EndpointSecurity File Events

`EndpointSecurityFileEventPublisher` is registered as `endpointsecurity_fim` and provides EndpointSecurity file-integrity-monitoring events. Its specialized subscription and event contexts extend the process-event model with `filename` and `dest_filename` fields for file operations.

The publisher maintains configured file paths and excluded paths, plus literal and prefix mute lists. It also defines default muted system-service paths to reduce high-volume or operationally noisy events. The `disable_endpointsecurity_fim` flag controls whether this source is disabled, and `es_fim_enable_open_events` controls the optional open-event stream because of its performance impact. `ESProcessFileEventSubscriber` consumes matching file contexts.

### EndpointSecurity Utilities

The `es_utils.cpp` helpers normalize native EndpointSecurity process structures for both EndpointSecurity publishers. The `proc_vnodepathinfo` component is used by `getCwdPathFromPid` to obtain a process working directory.

Important transformations include:

- Audit-token conversion into process and credential fields.
- Safe extraction of executable, signing, team, and token strings.
- Conversion of the code-directory hash into hexadecimal text.
- Condensation of code-signing state into readable flags such as `NOT_VALID`, `ADHOC`, `NOT_RUNTIME`, and `INSTALLER`.
- Lookup of the username associated with the real user ID.
- Quoting of serialized values when delimiters or quotation marks are present.

EndpointSecurity client failures are translated into diagnostic text by `getEsNewClientErrorMessage`, including missing entitlements, TCC permission failures, missing root privileges, and client-capacity errors.

### FSEvents

`FSEventsEventPublisher` is registered as `fsevents` and wraps Apple's FSEvents notification API. `FSEventsSubscriptionContext` describes a watched path, an event-action mask, recursion behavior, and the configuration category that produced the subscription. `FSEventsEventContext` contains the stream reference, event flags, transaction identifier, path, and normalized action.

Configuration is deliberately two-stage:

1. `transformSubscription` canonicalizes configured paths, resolves recursive patterns, preserves wildcard information, and produces the native path set.
2. The publisher builds an excluded-path set and starts or restarts the FSEvent stream.

At callback time, `shouldFire` applies the subscription path and action rules. The publisher can flush kernel-buffered events and has test controls for immediate delivery and self-generated events. The `PathSet` abstraction from the shared event layer supports pattern-aware exclusion and matching.

### IOKit Device Events

`IOKitEventPublisher` is registered as `iokit` and monitors device attach and detach notifications. `IOKitSubscriptionContext` can filter by bus type, vendor identifier, and model identifier. `IOKitEventContext` reports the action, device type, vendor and model values, identifiers, registry path, driver, version, and serial number.

The publisher uses an IOKit notification port, attach iterator, detach callback, and a Core Foundation run loop. `DeviceTracker` stores the device state needed to correlate notifications. An atomic started flag prevents the initial iterator seed, which represents existing devices, from being emitted as newly attached devices.

### OpenBSM Audit Events

`OpenBSMEventPublisher` is registered as `openbsm` and reads the macOS audit pipe at `/dev/auditpipe`. A subscription identifies an OpenBSM event ID, such as the event ID associated with an execution operation. The event context retains the event ID, parsed `tokenstr_t` values, and the buffer holding the native audit record.

Setup opens the audit pipe and, when audit configuration is enabled, configures local preselection. The publisher maps osquery feature flags to audit classes:

- `pc` for process events.
- `nt` for network events.
- `lo` and `aa` for login and authorization events.
- `fc`, `fd`, `fw`, `fr`, `fa`, and `fm` for file events.

The polling loop waits with `select`, reads complete audit records, extracts the event ID from the supported header token variants, and discards records whose IDs are not currently subscribed. `shouldFire` performs exact event-ID matching. Audit-pipe access and the subscribed event-ID set are protected by separate mutexes.

### Event Taps

`EventTappingEventPublisher` is registered as `event_tapping` and wraps the Application Services event-tap API. Its contexts are intentionally lightweight because the native event tap and the eventual subscriber determine the useful event details. The publisher owns a Mach port, run-loop source, and run loop; `eventCallback` is the native callback entry point.

`EventTappingConsumerRunner` is the dispatched consumer service associated with this publisher. Lifecycle methods provide setup, teardown, stop, run, and restart behavior, while `shouldFire` uses the common subscription matching path.

### SCNetwork Reachability

`SCNetworkEventPublisher` is registered as `scnetwork` and wraps SystemConfiguration reachability. A subscription can monitor either a hostname or an IPv4 or IPv6 address. `SCNetworkSubscriptionContext` contains the target type, target string, address family, and reachability flag mask. The event context retains the originating subscription and observed flags, allowing matching to be identity-based.

The publisher creates one reachability target per configured subscription, associates the subscription context with the native callback context, schedules targets on the publisher run loop, and unschedules them during stop or teardown. If no configured target exists, it creates a `localhost` name target so the run loop has a valid default source. Address construction uses `sockaddr`, `sockaddr_in`, and `sockaddr_in6` structures.

## Configuration and Operational Controls

The module exposes controls that affect source availability and event volume. The exact command-line or configuration mechanism is supplied by the shared osquery configuration system.

| Control | Effect |
| --- | --- |
| `disable_endpointsecurity` | Disables process EndpointSecurity intake. |
| `disable_endpointsecurity_fim` | Disables EndpointSecurity file-event intake. |
| `es_fim_mute_path_literal` | Provides comma-delimited file paths to mute exactly. |
| `es_fim_mute_path_prefix` | Provides comma-delimited path prefixes to mute. |
| `es_fim_enable_open_events` | Enables EndpointSecurity open events, which may increase overhead. |
| `disable_audit` | Prevents OpenBSM audit-pipe setup. |
| `audit_allow_config` | Enables audit-pipe preselection configuration. |
| `audit_allow_process_events` | Includes the process audit class. |
| `audit_allow_sockets` | Includes the network audit class. |
| `audit_allow_user_events` | Includes login and authorization audit classes. |
| `audit_allow_fim_events` | Includes audit file-event classes. |

EndpointSecurity also has platform and security prerequisites. The process must satisfy the operating-system requirements for the API, possess the required entitlement and TCC permissions, and run with sufficient privileges. Setup failures are surfaced through status values and log messages rather than silently producing empty event streams.

## Concurrency and Resource Ownership

The publishers combine native callback threads with osquery-managed publisher threads. Core Foundation run loops are owned by the relevant publisher and stopped before their associated native objects are released. Mutexes protect mutable target collections, run-loop state, audit-pipe access, event-ID sets, and device tracking. EndpointSecurity clients are explicitly torn down by publisher destructors and lifecycle methods.

Native resources that require paired cleanup include:

- Disk Arbitration sessions and run loops.
- EndpointSecurity clients.
- FSEvent streams and exclusion-path state.
- IOKit notification ports, iterators, and tracked devices.
- The OpenBSM audit pipe and decoded audit buffers.
- Event-tap Mach ports and run-loop sources.
- SCNetwork reachability references and callback contexts.

## Relationship to Neighboring Modules

The Osquery Events Darwin module depends conceptually on the shared Osquery Events module for `EventPublisher`, `EventSubscriber`, `EventContext`, `SubscriptionContext`, path matching, registry integration, and subscriber dispatch. The Darwin event-table module consumes these publishers through subscribers for disk, file, hardware, OpenBSM process and socket, and user-interaction tables.

The shared core, registry, logger, status, flags, filesystem, and system utility modules provide lifecycle, diagnostics, configuration, synchronization, process metadata, and common platform helpers. Those modules are separate from the Darwin-specific native adapters documented here.

## Troubleshooting Guidance

When a Darwin event table is empty, inspect the source in this order:

1. Confirm the relevant publisher is enabled and registered.
2. Check that the operating-system API is available on the running macOS version.
3. Check status and warning logs for entitlement, TCC, root-privilege, audit-pipe, or native-resource failures.
4. Verify that the subscription context is not filtering the event unintentionally.
5. For FSEvents and EndpointSecurity file events, review excluded, muted, and recursive path handling.
6. For OpenBSM, verify audit preselection flags and the requested event ID.
7. For SCNetwork, verify the target type, address family, and reachability mask.
8. For IOKit, distinguish initial device enumeration from later attach notifications.

## Component Inventory

| Native source | Publisher | Subscription context | Event context |
| --- | --- | --- | --- |
| Disk Arbitration | `DiskArbitrationEventPublisher` | `DiskArbitrationSubscriptionContext` | `DiskArbitrationEventContext` |
| EndpointSecurity process | `EndpointSecurityPublisher` | `EndpointSecuritySubscriptionContext` | `EndpointSecurityEventContext` |
| EndpointSecurity file | `EndpointSecurityFileEventPublisher` | `EndpointSecurityFileSubscriptionContext` | `EndpointSecurityFileEventContext` |
| FSEvents | `FSEventsEventPublisher` | `FSEventsSubscriptionContext` | `FSEventsEventContext` |
| IOKit | `IOKitEventPublisher` | `IOKitSubscriptionContext` | `IOKitEventContext` |
| OpenBSM | `OpenBSMEventPublisher` | `OpenBSMSubscriptionContext` | `OpenBSMEventContext` |
| Application Services event tap | `EventTappingEventPublisher` | `EventTappingSubscriptionContext` | `EventTappingEventContext` |
| SCNetwork reachability | `SCNetworkEventPublisher` | `SCNetworkSubscriptionContext` | `SCNetworkEventContext` |

## Source Component Coverage

The documented core components are defined in the Darwin event headers and implementation files represented by this module:

- `diskarbitration.h`: disk subscription and event contexts.
- `endpointsecurity.h`: process and file subscription and event contexts, publishers, and subscribers.
- `es_utils.cpp`: `proc_vnodepathinfo`-based process metadata and EndpointSecurity normalization helpers.
- `event_taps.h`: event-tap subscription and event contexts and publisher lifecycle.
- `fsevents.h`: path-aware filesystem subscription and event contexts and publisher lifecycle.
- `iokit.h`: device tracking, subscription and event contexts, and IOKit callbacks.
- `openbsm.h` and `openbsm.cpp`: audit contexts, audit-pipe setup, token decoding, polling, and event-ID filtering.
- `scnetwork.h` and `scnetwork.cpp`: reachability contexts, target construction, callback dispatch, and run-loop scheduling.
