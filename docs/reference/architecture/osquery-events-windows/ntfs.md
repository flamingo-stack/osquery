# NTFS File Events

The NTFS File Events module implements Windows NTFS file-change monitoring for osquery. It connects the Windows USN Journal to osquery's event-publisher framework, translates native journal records into normalized event records, resolves file reference numbers into paths, and delivers batches of file events to subscribers.

The module is composed of two closely coupled layers:

- **USN Journal Reader** — an asynchronous operating-system reader that parses native `USN_RECORD` entries and produces typed `USNJournalEventRecord` values.
- **NTFS Event Publisher** — a publisher that manages monitored drives, resolves paths, combines rename records, applies subscription filters, and emits `NTFSEventContext` batches.

The implementation is Windows-specific and is represented by `osquery/events/windows/ntfs_event_publisher.h` and `osquery/events/windows/usn_journal_reader.h`.

## Module Scope

Ntfs is responsible for the event-ingestion and normalization path between the NTFS USN Journal and osquery subscribers. It owns the following concerns:

1. Representing volume and file-reference identity.
2. Reading and parsing journal records asynchronously.
3. Decompressing native reason flags into distinct semantic events.
4. Resolving file and directory paths from reference numbers.
5. Correlating old and new rename records.
6. Filtering events according to subscriber interest in paths or file reference numbers.
7. Publishing normalized event batches through osquery's event framework.

It does not define a query table or a persistent event store in the provided components. Persistence, scheduling, and downstream handling are supplied by the surrounding osquery event infrastructure.

## Architecture Overview

The following diagram shows the principal runtime relationships exposed by the module's interfaces.

```mermaid
flowchart LR
    Journal["Windows NTFS USN Journal"] --> Reader["USNJournalReader service"]
    Reader --> Context["USNJournalReaderContext"]
    Context --> Publisher["NTFSEventPublisher"]
    Publisher --> Resolve["Path resolution and rename correlation"]
    Resolve --> Filter["Subscription filtering"]
    Filter --> EventContext["NTFSEventContext"]
    EventContext --> Subscribers["osquery event subscribers"]
    Publisher --> Volumes["VolumeData and drive handles"]
```

### Main Components

| Component | Responsibility | Important state |
| --- | --- | --- |
| `USNFileReferenceNumber` | Stores a volume-local file identity in a form that supports multiple Windows identifier formats. | Byte vector containing the native identifier. |
| `USNJournalEventRecord` | Represents one normalized journal event before publisher-level path enrichment. | Event type, name, timestamps, attributes, node reference, parent reference, and drive letter. |
| `USNJournalReaderContext` | Shares records and lifecycle state between a reader service and the publisher. | Drive letter, termination flag, processed records, mutex, and condition variable. |
| `USNJournalReader` | Runs as an asynchronous internal service and transforms native journal data into typed records. | Private implementation state and per-file event-type tracking. |
| `VolumeData` | Holds handles and the root reference needed to work with a monitored volume. | Volume handle, root-folder handle, and root file reference number. |
| `USNJournalReaderInstance` | Groups one reader, its shared context, and publisher-side caches for a drive. | Parent-reference cache and rename map. |
| `NTFSEventSubscriptionContext` | Describes which paths and reference numbers a subscriber wants to receive. | Category plus write-only and always-accessible path/reference sets. |
| `NTFSEventRecord` | Publisher-facing event representation with resolved paths and metadata. | Current path, optional old path, event metadata, and partial-resolution status. |
| `NTFSEventContext` | Carries a batch of publisher-facing events to subscribers. | A vector of `NTFSEventRecord` values. |
| `NTFSEventPublisher` | Coordinates readers, configuration, path resolution, filtering, and event delivery. | Private drive/reader state and lifecycle operations. |

## Data Model

### File Reference Identity

`USNFileReferenceNumber` is the module's portable wrapper around a Windows file identity. Its backing byte vector can hold identifiers assigned from:

- A 64-bit value such as `DWORDLONG`.
- A Windows `FILE_ID_128` value.
- A Windows `GUID` value.

The type supplies equality, inequality, ordering, string conversion, stream output, and a standard-library hash specialization. This allows the same identity to be used in ordered maps, unordered sets, and unordered maps. Ntfs uses those properties for filtering, rename correlation, parent-directory caching, and deduplication.

A reference number identifies a file or directory within a volume. Consequently, path resolution also requires the drive letter and, where applicable, the parent reference number.

### Native and Normalized Records

The reader produces `USNJournalEventRecord` values. These retain the journal-oriented representation:

- `type` identifies the semantic change.
- `name` contains the name found in the journal record.
- `node_ref_number` and `parent_ref_number` identify the file and its parent.
- `update_sequence_number` identifies the journal change.
- `record_timestamp` records the event time.
- `attributes` contains Windows file attributes.
- `drive_letter` identifies the volume used for resolution.

The publisher converts these into `NTFSEventRecord` values. The publisher-facing record adds resolved `path` and, for a completed rename, `old_path`. It also carries a `partial` flag when only a file or directory name could be recovered rather than a complete path.

```mermaid
flowchart TD
    Native["Native USN_RECORD"] --> Parse["USNParsers extraction"]
    Parse --> JournalRecord["USNJournalEventRecord"]
    JournalRecord --> Normalize["Publisher normalization"]
    Normalize --> PathRecord["NTFSEventRecord"]
    PathRecord --> Batch["NTFSEventContext event_list"]
```

### Event Types

`USNJournalEventRecord::Type` covers file and directory changes, including creation, deletion, writes, overwrites, truncation, link changes, security and integrity changes, object identifier changes, alternate data stream changes, reparse-point changes, indexing changes, and the old-name/new-name halves of rename operations.

`USNJournalEventRecord::isWriteOperation` provides the common classification used when a subscription distinguishes write or delete activity from read-like access. The detailed mapping from Windows reason bits to internal event types is handled by `USNParsers::GetEventType`.

The module also exposes two lookup maps:

- `kWindowsFileAttributeMap` maps Windows attribute bits to descriptions.
- `kNTFSEventToStringMap` maps internal event types to descriptions.

These maps support consistent interpretation and formatting of normalized records.

## USN Journal Reader

`USNJournalReader` derives from osquery's `InternalRunnable`, so each monitored drive can have an asynchronous reader service. The reader shares a `USNJournalReaderContext` with the publisher rather than returning records directly from the service call.

### Reader Lifecycle

The reader lifecycle is divided into initialization, acquisition, processing, dispatch, and shutdown:

1. `initialize` prepares reader state for the assigned volume.
2. `acquireRecords` obtains native journal records from the volume.
3. `processAcquiredRecords` parses and transforms the native records.
4. `dispatchEventRecords` appends processed records to the shared context and wakes the publisher.
5. `start` runs the service entry point.
6. `stop` performs cleanup after termination is requested.

The shared context's `terminate` flag allows the publisher or lifecycle code to stop a reader when a volume is no longer monitored or no subscription needs it. `processed_records_mutex` protects the pending record list, and `processed_records_cv` allows the publisher to wait for new records without continuously polling.

```mermaid
stateDiagram-v2
    [*] --> Initializing
    Initializing --> Reading: "initialize succeeds"
    Reading --> Processing: "native records acquired"
    Processing --> Waiting: "records dispatched"
    Waiting --> Reading: "reader remains active"
    Reading --> Stopping: "termination requested"
    Processing --> Stopping: "termination requested"
    Waiting --> Stopping: "termination requested"
    Stopping --> [*]
```

### Native Record Parsing

The `USNParsers` namespace isolates extraction of fields from `USN_RECORD` values. Its functions retrieve:

- Update sequence numbers.
- Node and parent file reference numbers.
- Timestamps.
- Windows file attributes.
- The reason bit field.
- The event name string.

`GetEventType` converts an individual reason bit and the record's file attributes into an internal event type. This keeps Windows record-layout and reason-bit handling separate from publisher logic.

A single native reason field can represent multiple changes. `USNJournalReader::DecompressRecord` expands those reasons into distinct `USNJournalEventRecord` values. `ProcessAndAppendUSNRecord` parses one native record, performs that expansion, and appends the resulting records to a destination vector.

The reader maintains a `USNPerFileLastRecordType` map while processing. This ordered map tracks the most recent event type for each file reference and supports deduplication or sequencing decisions while limiting retained state.

## NTFS Event Publisher

`NTFSEventPublisher` derives from `EventPublisher<NTFSEventSubscriptionContext, NTFSEventContext>`. Its public lifecycle is:

- `setUp` initializes publisher resources.
- `configure` reads or reapplies the configured drive set.
- `run` acquires records and emits events to subscribers.
- `tearDown` releases publisher resources.

The publisher configuration is an `unordered_set<char>` of drive letters. `readConfiguration` obtains that set, while `restartJournalReaderServices` ensures that active drives have corresponding reader services.

### Drive and Volume Management

`VolumeData` stores the handles required to query a monitored volume and its root folder, together with the root folder's reference number. `getVolumeData` populates this structure for a drive letter.

The publisher maintains drive-related state privately. `releaseDriveHandleMap` releases cached drive handles during cleanup or reconfiguration. The reader context retains the drive letter so that records can be resolved against the correct volume.

### Path Resolution

USN records provide file names and reference numbers, but a subscriber generally needs a path. The publisher exposes two resolution strategies:

- `getPathFromReferenceNumber` attempts to resolve a complete path from a file reference number using the Windows file identity APIs.
- `getPathFromParentFRN` builds a path from a basename and its parent reference number, using a `ParentFRNCache` to avoid repeating directory lookups.

`ParentFRNCache` maps a parent `USNFileReferenceNumber` to a directory name. The cache is associated with a `USNJournalReaderInstance`, so the cached directory relationships travel with the reader for a particular drive.

Path resolution can be incomplete. `NTFSEventRecord::partial` explicitly communicates that the publisher recovered only a file or folder name in `path` or `old_path`.

### Rename Correlation

NTFS rename activity is exposed as separate old-name and new-name records. The publisher uses `USNJournalReaderInstance::rename_path_mapper`, an ordered map keyed by file reference number, to retain rename information and merge the two halves into one publisher-facing event.

The ordering allows older entries to be removed first when the map must be bounded. A completed rename is represented by:

- `path` containing the new path.
- `old_path` containing the previous path.
- The shared node reference and event metadata from the journal records.

If only one half is available or path reconstruction fails, the resulting record can remain partial.

## Subscription Filtering

`NTFSEventSubscriptionContext` describes subscriber interest. It contains a category plus four collections:

| Collection | Meaning |
| --- | --- |
| `write_paths` | Paths included for write or delete operations. |
| `write_frns` | File reference numbers included for write or delete operations. |
| `access_paths` | Paths always included, including read-like activity. |
| `access_frns` | File reference numbers always included, including read-like activity. |

The distinction between write-only and always-accessible sets lets the event system avoid forwarding every journal event while still preserving important activity for selected files and directories. The `FileEventPublisher` is declared as a friend so the publisher framework can construct and manage subscription details without exposing additional mutators in the context type.

## End-to-End Event Flow

```mermaid
sequenceDiagram
    participant NTFS as "NTFS USN Journal"
    participant Reader as "USNJournalReader"
    participant Shared as "Reader Context"
    participant Publisher as "NTFSEventPublisher"
    participant Subscriber as "Event Subscriber"
    NTFS->>Reader: "Expose native USN records"
    Reader->>Reader: "Parse fields and decompress reason flags"
    Reader->>Shared: "Append processed records"
    Shared-->>Publisher: "Signal pending records"
    Publisher->>Publisher: "Resolve paths and correlate renames"
    Publisher->>Publisher: "Apply subscription path and FRN filters"
    Publisher->>Subscriber: "Publish NTFSEventContext batch"
```

In practical terms, the publisher's `run` operation obtains records through `acquireJournalRecords`, enriches them with volume and path information, and forwards the resulting `NTFSEventContext` to matching subscribers. The reader and publisher communicate through shared memory protected by the context mutex and condition variable.

## Processing Responsibilities by Layer

```mermaid
flowchart TD
    Capture["Capture native journal data"] --> Decode["Decode fields and reason bits"]
    Decode --> Expand["Expand compound reasons"]
    Expand --> Queue["Queue typed records"]
    Queue --> Acquire["Publisher acquires records"]
    Acquire --> Identify["Resolve volume and file identity"]
    Identify --> Rename["Merge rename halves"]
    Rename --> Filter["Apply subscription interest"]
    Filter --> Publish["Publish event batch"]
```

This separation is important for maintainability. Windows-specific record parsing stays in `USNParsers` and `USNJournalReader`, while subscriber-specific behavior and path enrichment stay in `NTFSEventPublisher`.

## Lifecycle and Reconfiguration

The publisher is designed to handle startup and configuration reloads:

1. `setUp` establishes the initial publisher state.
2. `configure` reads the configured drive letters.
3. Reader services are started or restarted for required drives.
4. `run` consumes and publishes records while subscriptions are active.
5. A later `configure` call reconciles the active reader set with the new configuration.
6. Readers for removed drives are terminated and their handles are released.
7. `tearDown` stops remaining services and releases cached resources.

The `terminate` flag in each reader context is the coordination point for stopping an individual reader. This design avoids making the publisher perform synchronous journal reads and allows each drive to be processed independently.

## Error and Incomplete-Data Semantics

The APIs return osquery `Status` values for initialization, acquisition, path resolution, and lifecycle operations. Callers should treat a failed status as an inability to complete that operation rather than assuming that an event was fully discarded.

The event model also represents degraded results explicitly:

- `partial` indicates that only a name or incomplete path was recovered.
- An empty `old_path` is expected when an event is not a completed rename or when the old path could not be reconstructed.
- A missing or unavailable volume handle prevents reference-based path resolution for that drive.
- Reader termination is represented by the shared atomic flag and is part of normal reconfiguration and shutdown behavior.

## Memory and Concurrency Considerations

The reader and publisher share vectors and lifecycle state across threads. The principal synchronization points are:

- `processed_records_mutex` protects `processed_record_list`.
- `processed_records_cv` wakes the publisher when records become available.
- `terminate` is atomic so the reader can observe shutdown without an unsynchronized flag access.
- `USNJournalReaderInstance` caches are owned alongside the reader context and should be treated as drive-scoped state.

Several record and context types are explicitly checked or designed to be move-constructible. This supports efficient movement of records into vectors and event batches rather than unnecessary copying of record metadata.

## Extension and Maintenance Guidance

When changing this module, keep the boundaries between layers intact:

- Add new Windows reason-bit handling in `USNParsers::GetEventType` and the `USNJournalEventRecord::Type` mapping.
- Preserve `USNJournalReader::DecompressRecord` behavior when one native record represents multiple semantic changes.
- Update both the reader-facing and publisher-facing representations when adding event metadata.
- Keep file-reference hashing, ordering, and equality consistent if the identity representation changes.
- Treat rename correlation and parent-reference caching as drive-scoped behavior.
- Preserve synchronization around the shared processed-record list.
- Maintain explicit partial-path signaling rather than silently presenting a basename as a complete path.

## Summary

Ntfs is the Windows file-event ingestion pipeline in osquery. `USNJournalReader` asynchronously converts native NTFS journal records into typed events, and `NTFSEventPublisher` turns those events into subscriber-oriented records by resolving paths, correlating renames, applying filters, and publishing event batches. The design combines Windows file-reference identity, per-drive reader services, synchronized queues, and explicit incomplete-path semantics to provide scalable NTFS monitoring within osquery's event framework.
