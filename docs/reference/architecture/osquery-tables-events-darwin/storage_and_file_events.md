# Storage and File Events

The Storage And File Events module provides Darwin event subscribers for two kinds of host activity: disk and volume changes reported through Disk Arbitration, and file-system changes reported through macOS FSEvents. It converts publisher-specific event contexts into osquery event rows and registers both subscribers through the event-subscriber registry.

The module contains two core components:

- `DiskEventSubscriber`, implemented in `osquery/tables/events/darwin/disk_events.cpp`.
- `FileEventSubscriber`, implemented in `osquery/tables/events/darwin/file_events.cpp`.

Both components are event-table integrations rather than standalone services. Their publishers detect operating-system activity, their subscribers normalize the activity into rows, and the event framework makes those rows available to osquery consumers.

## Purpose And Scope

The Storage And File Events module is responsible for:

- Listening for logical disk and volume events on Darwin systems.
- Excluding physical-disk events from the disk subscription.
- Listening to configured file paths through FSEvents.
- Reconfiguring file subscriptions when the osquery file configuration changes.
- Adding temporary listeners for mounted volumes.
- Emitting normalized rows with event metadata and, for file events, file-stat and hash enrichment.

The module does not implement the operating-system event publishers. Disk Arbitration and FSEvents publishers provide the event contexts consumed here. It also does not own the general event queue, registry, configuration store, or file metadata implementation; those are supplied by the surrounding osquery framework.

## Architecture Overview

The module follows the standard osquery event-subscriber pattern. Each subscriber is registered under the `event_subscriber` registry and binds a callback to a Darwin publisher.

```mermaid
flowchart LR
    DiskArbitration["Disk Arbitration Publisher"] --> DiskSubscriber["DiskEventSubscriber"]
    FSEvents["FSEvents Publisher"] --> FileSubscriber["FileEventSubscriber"]
    Config["osquery Configuration"] --> FileSubscriber
    DiskSubscriber --> DiskRows["Disk Event Rows"]
    FileSubscriber --> FileRows["File Event Rows"]
    FileSubscriber --> FileMetadata["File Metadata And Hash Enrichment"]
    FileMetadata --> FileRows
    Registry["Event Subscriber Registry"] --> DiskSubscriber
    Registry --> FileSubscriber
```

### Component Responsibilities

| Component | Publisher | Configuration source | Main output |
| --- | --- | --- | --- |
| `DiskEventSubscriber` | `DiskArbitrationEventPublisher` | Subscriber context initialized in `init` | Disk and volume attributes |
| `FileEventSubscriber` | `FSEventsEventPublisher` | `Config::get().files(...)` | File action, path, category, transaction, and decorated file data |

## Registration And Lifecycle

Both subscribers use the `REGISTER` macro to enter the event-subscriber pseudo-plugin registry:

- `disk_events` registers `DiskEventSubscriber`.
- `file_events` registers `FileEventSubscriber`.

At initialization, the event framework can construct these subscribers and invoke their lifecycle methods. The disk subscriber establishes its subscription in `init`. The file subscriber uses `init` as a successful no-op and performs path subscription work in `configure`, allowing configuration changes to replace existing subscriptions.

```mermaid
sequenceDiagram
    participant Registry as Event Subscriber Registry
    participant Subscriber as Event Subscriber
    participant Publisher as Darwin Event Publisher
    participant Consumer as Event Consumer
    Registry->>Subscriber: Construct registered subscriber
    Subscriber->>Subscriber: Initialize lifecycle state
    Subscriber->>Publisher: Create subscription context
    Subscriber->>Publisher: Register callback
    Publisher-->>Subscriber: Deliver operating-system event
    Subscriber->>Subscriber: Build normalized row
    Subscriber-->>Consumer: Add event row
```

## Disk Event Processing

`DiskEventSubscriber` derives from `EventSubscriber<DiskArbitrationEventPublisher>`. Its `init` method creates a subscription context and explicitly sets `physical_disks` to `false`. Consequently, the subscriber focuses on logical disk or volume activity rather than physical-disk events.

The callback copies Disk Arbitration context fields into a row:

| Row column | Source field | Meaning |
| --- | --- | --- |
| `action` | `ec->action` | Disk or volume action |
| `path` | `ec->path` | Associated device or mount path |
| `name` | `ec->name` | Device or volume name |
| `device` | `ec->device` | Device identifier |
| `uuid` | `ec->uuid` | Volume UUID |
| `size` | `ec->size` | Reported storage size |
| `ejectable` | `ec->ejectable` | Whether the media is ejectable |
| `mountable` | `ec->mountable` | Whether the media can be mounted |
| `writable` | `ec->writable` | Whether the media is writable |
| `content` | `ec->content` | Reported content type |
| `media_name` | `ec->media_name` | Media name |
| `vendor` | `ec->vendor` | Vendor information |
| `filesystem` | `ec->filesystem` | Detected file-system type |
| `checksum` | `ec->checksum` | Event or media checksum information |

For an `add` action, the callback attempts to convert `ec->disk_appearance_time` to an `EventTime` using Boost lexical conversion. The conversion is intentionally best-effort through `try_lexical_convert`; malformed or unavailable values do not raise an exception from this conversion path. The resulting local `EventTime` is not otherwise assigned to a row in this component, so row timestamp behavior remains governed by the surrounding event framework.

```mermaid
flowchart TD
    DiskEvent["Disk Arbitration Event"] --> Filter["Exclude Physical Disks"]
    Filter --> Fields["Copy Disk And Volume Fields"]
    Fields --> AddCheck{"Action Is Add?"}
    AddCheck -->|"Yes"| Convert["Try Disk Appearance Time Conversion"]
    AddCheck -->|"No"| Emit["Add Event Row"]
    Convert --> Emit
```

## File Event Processing

`FileEventSubscriber` derives from `EventSubscriber<FSEventsEventPublisher>`. Its `configure` method is the central subscription-management operation:

1. Remove all existing FSEvents subscriptions.
2. Read configured file categories and paths through `Config::get().files(...)`.
3. Create one subscription context for each configured path.
4. Store the configuration category in the subscription context.
5. Register `Callback` for each path.

This replacement strategy prevents stale paths from remaining subscribed after configuration changes.

### File Event Row Construction

The callback first ignores events whose action is empty. For valid events, it creates a row with the following base fields:

| Row column | Value |
| --- | --- |
| `action` | FSEvents action string |
| `target_path` | Event path |
| `category` | Category from the matching subscription context |
| `transaction_id` | FSEvents transaction identifier converted to an integer |

The callback then calls `decorateFileEvent`. It passes the event path and requests the additional created-or-updated processing only when the action is `CREATED` or `UPDATED`. This decoration supports metadata and hash-related enrichment and allows the resulting event data to be joined with file-table information.

Finally, the completed row is added to the subscriber's event output.

```mermaid
flowchart TD
    FileEvent["FSEvents Event"] --> ActionCheck{"Action Empty?"}
    ActionCheck -->|"Yes"| Ignore["Ignore Event"]
    ActionCheck -->|"No"| MountCheck{"Mount Flag Set?"}
    MountCheck -->|"Yes"| DynamicSubscribe["Subscribe To Mounted Path Wildcard"]
    MountCheck -->|"No"| Build["Build Base Event Row"]
    DynamicSubscribe --> Build
    Build --> Decorate["Decorate With File Metadata And Hash Data"]
    Decorate --> Emit["Add File Event Row"]
```

## Mounted-Volume Handling

When an event carries `kFSEventStreamEventFlagMount`, the callback creates an additional subscription context for the mounted path. The new path is formed by appending `/*` to `ec->path`, and its category is set to `tmp`.

The subscription operation is wrapped in a `std::packaged_task`, moved into a detached `std::thread`, and started asynchronously. This avoids performing the subscription operation inline in the event callback. The implementation deliberately calls `subscribe` from the subscriber context, while the source comment notes that publisher configuration may be the more appropriate abstraction for some subscription changes.

The dynamically added subscription is independent of the paths loaded from `Config::get().files(...)`. A later call to `configure` begins by calling `removeSubscriptions`, which clears the subscriber's existing subscriptions before rebuilding them from configuration.

## Data Flow And Dependencies

The implementation depends on the following framework areas:

- `osquery/core/tables.h` supplies event-table types such as `Row` and the subscriber integration used to publish rows.
- `osquery/events/darwin/diskarbitration.h` supplies the Disk Arbitration publisher and callback context types.
- `osquery/events/darwin/fsevents.h` supplies the FSEvents publisher, event context, subscription context, and mount flag.
- `osquery/events/eventsubscriber.h` supplies the event subscriber base abstraction used by the file subscriber.
- `osquery/config/config.h` supplies configured file categories and paths.
- `osquery/tables/events/event_utils.h` supplies `decorateFileEvent`.
- `osquery/registry/registry_factory.h` supplies the registration mechanism used by both subscribers.
- `osquery/logger/logger.h` supplies verbose logging used while file subscriptions are created.
- Boost lexical conversion is used for disk appearance time conversion.
- The C++ standard library supplies futures, packaged tasks, threads, strings, and vectors used by file subscription handling.

```mermaid
flowchart TD
    Framework["osquery Event Framework"] --> DiskPublisher["Disk Arbitration Publisher"]
    Framework --> FilePublisher["FSEvents Publisher"]
    ConfigStore["Configuration Store"] --> FileConfiguration["Configured File Paths"]
    DiskPublisher --> DiskSubscriber["DiskEventSubscriber"]
    FilePublisher --> FileSubscriber["FileEventSubscriber"]
    FileConfiguration --> FileSubscriber
    FileSubscriber --> EventUtils["File Event Utilities"]
    EventUtils --> FileRows["Enriched File Rows"]
    DiskSubscriber --> DiskRows["Disk Rows"]
```

## Operational Behavior

### Subscription Updates

File subscriptions are configuration-driven. A configuration update should cause the event framework to invoke `configure`, after which the subscriber removes old subscriptions and installs the current set. Each configured path retains its category through the subscription context, so the callback can label the emitted row without consulting configuration again.

### Event Filtering

The module applies filtering at two levels:

- Disk events exclude physical disks by setting `physical_disks` to `false` in the disk subscription context.
- File events with an empty action are ignored immediately.

No additional path filtering is performed in the callbacks. The configured path set and the FSEvents publisher determine which paths produce events.

### Enrichment Cost

File-event decoration is requested for every accepted file event, while the created-or-updated boolean is true only for `CREATED` and `UPDATED` events. Consumers should account for the fact that metadata and hashing can add work to event processing, particularly for high-volume paths.

### Concurrency

The normal callbacks execute in the event framework's publisher context. Mount-triggered wildcard subscription is dispatched to a detached thread using `std::packaged_task`. Because the thread is detached, lifecycle and shutdown coordination are delegated to the surrounding event framework and subscriber implementation.

## Failure And Edge Cases

- Empty FSEvents actions are treated as non-events and return success without adding a row.
- Disk appearance-time conversion is non-throwing and best-effort.
- A mount event may create a temporary wildcard subscription in the `tmp` category.
- Reconfiguration clears existing file subscriptions before installing replacements.
- The disk callback copies publisher-provided values directly; validation and normalization of those values belong to the publisher or downstream consumers.
- The file callback converts the transaction identifier with `INTEGER`, so the emitted representation follows osquery's integer-row conventions.

## Extension Guidance

When extending this module:

1. Preserve the event-subscriber registration names unless a registry migration is intentional.
2. Add new row fields consistently with the publisher context and the corresponding table schema.
3. Keep configuration-derived state in subscription contexts when the callback needs it.
4. Ensure new asynchronous subscription work has a clear shutdown and lifetime model.
5. Use the existing event utilities for file metadata and hash enrichment rather than duplicating file-table joins.
6. Keep Darwin-specific behavior in this module and avoid changing cross-platform event abstractions unless the behavior is shared by other subscribers.

## Summary

Storage And File Events connects Darwin operating-system notifications to osquery event rows. `DiskEventSubscriber` captures logical disk and volume activity while excluding physical-disk events. `FileEventSubscriber` manages configuration-driven FSEvents subscriptions, reacts to newly mounted paths, and enriches file changes with file metadata and hashing support. Together, the subscribers provide a normalized event boundary between Darwin publishers and osquery's event-table consumers.
