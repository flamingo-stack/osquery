# Hardware and User Interaction Events

The Hardware And User Interaction Events module contains the macOS event subscribers for hardware changes and user interaction notifications. It connects osquery's Darwin event publishers to the event-subscriber registry and converts publisher callbacks into osquery event rows.

The module currently contains two subscribers:

- `HardwareEventSubscriber`, which observes IOKit human-interface-device events and records device attachment and detachment metadata.
- `UserInteractionSubscriber`, which registers an event-tapping callback but currently emits an empty row for each callback.

This module is a child of [Darwin Event Tables](osquery-tables-events-darwin.md). Its sibling [Storage And File Events](storage_and_file_events.md) covers disk and file event subscriptions.

## Scope And Responsibilities

The module has four primary responsibilities:

1. Register each subscriber with the osquery event-subscriber registry.
2. Create and install subscriptions against the appropriate Darwin event publisher.
3. Translate native publisher context into an osquery `Row`.
4. Add the row to the subscriber's event stream and return a successful callback status.

It does not implement the underlying IOKit or event-tapping publishers. Those publishers provide the callback context consumed by the subscribers.

## Architecture Overview

```mermaid
flowchart LR
    Registry["Event Subscriber Registry"] --> Hardware["Hardware Event Subscriber"]
    Registry --> Interaction["User Interaction Subscriber"]
    Hardware --> IOKit["IOKit Event Publisher"]
    Interaction --> Tap["Event Tapping Publisher"]
    IOKit --> Hardware
    Tap --> Interaction
    Hardware --> HardwareRows["Hardware Event Rows"]
    Interaction --> InteractionRows["User Interaction Rows"]
```

`HardwareEventSubscriber` derives from `EventSubscriber<IOKitEventPublisher>`. `UserInteractionSubscriber` derives from `EventSubscriber<EventTappingEventPublisher>`. The registry entries are named `hardware_events` and `user_interaction_events`, respectively.

## Component Relationships

```mermaid
classDiagram
    class EventSubscriber
    class IOKitEventPublisher
    class EventTappingEventPublisher
    class HardwareEventSubscriber {
        +init() Status
        +Callback(ec, sc) Status
    }
    class UserInteractionSubscriber {
        +init() Status
        +configure() void
        +Callback(ec, sc) Status
    }

    EventSubscriber <|-- HardwareEventSubscriber
    EventSubscriber <|-- UserInteractionSubscriber
    HardwareEventSubscriber --> IOKitEventPublisher
    UserInteractionSubscriber --> EventTappingEventPublisher
```

The subscription context is created by the base subscriber API. The callback receives both an event context and a subscription context, although the current implementations only need the event context to construct their output.

## Hardware Event Subscriber

### Registration And Initialization

`HardwareEventSubscriber` is registered as an `event_subscriber` under the name `hardware_events`. During `init()`, it:

1. Creates a subscription context with `createSubscriptionContext()`.
2. Subscribes `HardwareEventSubscriber::Callback` to the subscription.
3. Returns `Status::success()`.

The subscriber is therefore ready to receive events as soon as initialization completes.

### Event Translation

The callback maps the native `IOKitEventContext` to a row. An action of `DEVICE_ATTACH` becomes `attach`; every other action becomes `detach`.

The following fields are copied from the event context:

| Row Field | Source Context Field | Meaning |
| --- | --- | --- |
| `action` | `action` | Device lifecycle action, either `attach` or `detach` |
| `path` | `path` | Native device path |
| `type` | `type` | Device type |
| `driver` | `driver` | Associated driver |
| `model_id` | `model_id` | Hardware model identifier |
| `model` | `model` | Hardware model name |
| `vendor_id` | `vendor_id` | Hardware vendor identifier |
| `vendor` | `vendor` | Hardware vendor name |
| `serial` | `serial` | Device serial value |
| `revision` | `version` | Device version or revision |

After populating the row, the callback calls `add(r)` and returns `Status::success()`.

### Hardware Event Flow

```mermaid
sequenceDiagram
    participant Registry as Event Registry
    participant Subscriber as Hardware Subscriber
    participant IOKit as IOKit Publisher
    participant Stream as Event Stream

    Registry->>Subscriber: Initialize subscriber
    Subscriber->>Subscriber: Create subscription context
    Subscriber->>IOKit: Subscribe callback
    IOKit-->>Subscriber: Device attach or detach context
    Subscriber->>Subscriber: Map action and device metadata
    Subscriber->>Stream: Add hardware event row
    Subscriber-->>IOKit: Return success status
```

### Action Semantics

The implementation explicitly distinguishes only the attach action. `DEVICE_ATTACH` is reported as `attach`; all other action values are reported as `detach`. Consumers should therefore treat the `action` value as the subscriber's normalized lifecycle classification rather than as a complete enumeration of every possible native IOKit action.

## User Interaction Subscriber

### Registration And Setup

`UserInteractionSubscriber` is registered as an `event_subscriber` under the name `user_interaction_events`. It uses `EventTappingEventPublisher` as its event source.

Its setup is split between two lifecycle methods:

- `init()` returns `Status(0)` without creating a subscription.
- `configure()` creates a subscription context and subscribes `UserInteractionSubscriber::Callback`.

This differs from the hardware subscriber, which installs its subscription in `init()`. The event framework must invoke `configure()` for the user interaction callback to be attached.

### Current Callback Behavior

The callback creates an empty `Row`, calls `add(r)`, and returns `Status(0)`. It does not currently copy any values from `EventTappingEventContext` into the row.

Consequently, this component establishes the subscription and event-row emission path, but it does not yet expose user interaction attributes. Any interpretation of the event beyond the fact that a callback occurred must be implemented by extending the callback's row mapping.

### User Interaction Flow

```mermaid
flowchart TD
    Configure["Configure User Interaction Subscriber"] --> Context["Create Subscription Context"]
    Context --> Subscribe["Subscribe Callback"]
    Subscribe --> Publisher["Event Tapping Publisher"]
    Publisher --> Callback["User Interaction Callback"]
    Callback --> EmptyRow["Create Empty Row"]
    EmptyRow --> Add["Add Row"]
    Add --> Success["Return Status 0"]
```

## End-To-End Data Flow

```mermaid
flowchart TD
    HardwareSource["IOKit Device Event"] --> HardwareContext["IOKit Event Context"]
    HardwareContext --> HardwareCallback["Hardware Callback"]
    HardwareCallback --> HardwareMapping["Map Device Fields"]
    HardwareMapping --> HardwareRow["Hardware Row"]

    InteractionSource["Event Tapping Notification"] --> InteractionContext["Event Tapping Context"]
    InteractionContext --> InteractionCallback["User Interaction Callback"]
    InteractionCallback --> InteractionRow["Empty Interaction Row"]

    HardwareRow --> EventStorage["osquery Event Stream"]
    InteractionRow --> EventStorage
```

The two paths share the subscriber framework and row-ingestion mechanism, but they differ in data richness. Hardware events are populated with device metadata, while user interaction events currently add an empty row.

## Dependencies And Integration Points

### Internal osquery APIs

- `osquery/core/tables.h` supplies the table and event-row types used by the hardware subscriber.
- `osquery/events/darwin/iokit.h` supplies the IOKit publisher and event context types.
- `osquery/events/darwin/event_taps.h` supplies the event-tapping publisher and context types.
- `osquery/registry/registry_factory.h` supplies the `REGISTER` mechanism used to expose both subscribers.
- `osquery/logger/logger.h` is included by the hardware implementation, although the shown callback does not directly log a message.

### Platform Boundary

Both subscribers are Darwin-specific. Their event sources depend on macOS facilities, and their source files live under the Darwin event-table implementation. They should not be treated as portable implementations for Linux or Windows event collection.

## Registration Matrix

| Subscriber | Registry Category | Registry Name | Publisher | Subscription Setup | Row Contents |
| --- | --- | --- | --- | --- | --- |
| `HardwareEventSubscriber` | `event_subscriber` | `hardware_events` | `IOKitEventPublisher` | `init()` | Device lifecycle and hardware metadata |
| `UserInteractionSubscriber` | `event_subscriber` | `user_interaction_events` | `EventTappingEventPublisher` | `configure()` | Empty row in the current implementation |

## Operational Considerations

- Hardware event consumers should account for missing or empty metadata because the subscriber copies publisher-provided values without additional validation or normalization.
- A non-`DEVICE_ATTACH` IOKit action is normalized to `detach` by the current implementation.
- User interaction events currently provide no event-specific fields, so downstream consumers should not assume that an empty row identifies a particular input device, gesture, application, or user action.
- The user interaction subscription depends on the framework calling `configure()` after initialization.
- Callback methods return success after adding their rows; no retry, filtering, or persistence policy is implemented in these files.

## Extension Guidance

When extending this module:

1. Preserve the registry names unless a compatibility change is intended.
2. Keep native-to-row field mapping explicit and document every new output field.
3. Decide how native action values outside the known set should be represented before changing the hardware action mapping.
4. For user interaction events, populate rows from the available event-tapping context only after confirming the context's privacy and permission behavior on supported macOS versions.
5. Keep subscription lifecycle changes aligned with the event framework's initialization and configuration phases.

## Source Files

- [Hardware Event Subscriber](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/events/darwin/hardware_events.cpp)
- [User Interaction Subscriber](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/events/darwin/user_interaction_events.cpp)
