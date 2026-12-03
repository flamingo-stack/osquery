# Osquery Events Windows

The Osquery Events Windows module provides Windows-native event collection for osquery. It connects operating-system event sources to osquery's publisher and subscription model, normalizes low-level records into structured contexts, and delivers them to subscribers.

The module contains three primary event families:

- Event Tracing for Windows (ETW) process and DNS events.
- NTFS USN Journal file-change events.
- Windows Event Log channel events.

It also includes the shared Windows subscription wrapper used to receive Event Log records and the data types that preserve event metadata, payloads, correlation keys, paths, timestamps, and security identities.

## Architecture Overview

The module is organized around asynchronous producers and event publishers. Native Windows APIs produce records, parser or enrichment stages normalize them, and subscribers consume publisher-specific event contexts.

```mermaid
flowchart LR
    OS["Windows Event Sources"] --> ETW["ETW Sessions"]
    OS --> USN["NTFS USN Journal"]
    OS --> WEL["Windows Event Log"]
    ETW --> ETP["ETW Publishers"]
    USN --> NTP["NTFS Event Publisher"]
    WEL --> WSP["Subscription and Parser Services"]
    ETP --> SUB["osquery Event Subscribers"]
    NTP --> SUB
    WSP --> SUB
```

## Module Responsibilities

### Event Tracing for Windows

The [Event Tracing for Windows](etw.md) area models ETW headers and payloads, manages kernel and user trace sessions, and exposes process and DNS publishers. Process events support start and stop payloads; DNS events carry query details, result data, and process identity information.

### NTFS File Events

The [NTFS File Events](ntfs.md) area reads USN Journal records asynchronously. It resolves file reference numbers into paths, merges rename records, filters events by subscribed paths or reference numbers, and emits batches of normalized file-change records.

### Windows Event Log

The [Windows Event Log](event_log.md) area subscribes to Windows Event Log channels, parses XML into property trees, converts normalized fields into `WELEvent` records, and publishes channel-specific event batches. Subscription contexts can also retain a character-frequency model used by publisher filtering.

## Event Flow

Each source has a source-specific acquisition mechanism, but all paths converge on structured event contexts. The context is kept separate from the subscription context so a single source event can be evaluated against multiple subscribers.

```mermaid
sequenceDiagram
    participant Native as "Windows API"
    participant Worker as "Source Worker"
    participant Parser as "Normalizer"
    participant Publisher as "Event Publisher"
    participant Subscriber as "Event Subscriber"

    Native->>Worker: Deliver native record
    Worker->>Parser: Parse and enrich record
    Parser->>Publisher: Create event context
    Publisher->>Subscriber: Evaluate subscription
    Subscriber->>Publisher: Consume matching event
```

## Core Data Model

### ETW Data

`EtwHeaderData` stores the raw `EVENT_HEADER`, the logical event type, provider type information, and Windows and Unix timestamps. `EtwEventData` combines that header with an `EtwPayloadVariant`. The variant can contain process-start, process-stop, or DNS request data, represented through shared pointers.

Process-start data includes process and parent identifiers, creation time, session, image, command line, user and mandatory-label SIDs, elevation information, sequence numbers, and readiness flags for kernel and user enrichment. Process-stop data carries exit status and the corresponding process identity fields. DNS data carries the originating process, query name and type, status, results, and user identity.

### NTFS Data

`USNFileReferenceNumber` is a volume-local file identity that supports comparison, hashing, and conversion to native Windows file identifiers. `USNJournalEventRecord` represents a decompressed journal reason such as creation, write, deletion, rename, or security change. `NTFSEventRecord` adds resolved paths, timestamps, attributes, drive letters, and a partial-resolution indicator.

### Windows Event Log Data

`WELEvent` is the normalized event-log representation. It records osquery and source timestamps, source and provider identity, computer name, event and task identifiers, severity level, process and thread identifiers, keywords, and serialized event data. Event XML is first transformed into a Boost property tree, then mapped into this structure.

## Lifecycle and Concurrency

ETW kernel and user sessions are long-running internal runnables. They initialize named trace sessions, stop stale sessions before startup, configure buffer properties, enable providers, and use pause and resume operations when provider configuration changes. Destruction stops the session and releases provider references.

The USN Journal reader runs as a dedicated service thread. It acquires records, translates native reason bits, decompresses compound records, and places processed records in a shared queue protected by a mutex and condition variable. The NTFS publisher wakes to consume the queue and dispatch batches.

Windows Event Log acquisition is split between `EvtSubscription`, which receives channel notifications, and `WindowsEventLogParserService`, which converts event lists into property-tree objects. The publisher reads those objects during its run cycle and emits channel-specific contexts.

```mermaid
flowchart TD
    Init["Initialize Publisher"] --> Configure["Read Configuration"]
    Configure --> Start["Start Native Worker"]
    Start --> Acquire["Acquire Records"]
    Acquire --> Normalize["Normalize and Enrich"]
    Normalize --> Dispatch["Dispatch Event Context"]
    Dispatch --> Acquire
    Dispatch --> Stop["Stop and Release Resources"]
```

## Configuration and Operational Considerations

ETW session buffer size, minimum and maximum buffer counts, and flush timers are controlled by hidden flags for kernel and user sessions. ETW provider configuration determines provider names, bitmasks, levels, trace flags, and kernel provider types.

NTFS monitoring is configured as a set of drive letters. The publisher maintains volume handles, root references, parent-reference caches, and rename maps. Subscription contexts distinguish paths and file reference numbers that should be included for writes from those that should always be included.

Windows Event Log subscriptions identify channels. Event processing retains channel association and can apply subscription-level filtering. Native resources and worker threads must be stopped during teardown to avoid stale trace sessions, open volume handles, or queued callbacks.

## Platform Boundaries

This module is Windows-specific and depends on Windows ETW, Event Log, NTFS, USN Journal, and file-system APIs. Its ETW payloads use Windows structures such as `EVENT_HEADER`, `FILETIME`, `EVENT_RECORD`, and `EVT_HANDLE`. Consumers should treat provider versions and native record schemas as compatibility boundaries.

## Sub-Module Documentation

- [Event Tracing for Windows](etw.md) describes ETW payloads, session management, and process and DNS publishers.
- [NTFS File Events](ntfs.md) describes USN Journal reading, path resolution, rename handling, and publication.
- [Windows Event Log](event_log.md) describes channel subscriptions, XML parsing, normalization, and publication.
