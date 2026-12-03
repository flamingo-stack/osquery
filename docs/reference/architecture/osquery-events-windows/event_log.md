# Windows Event Log

The Windows Event Log module is the Windows Event Log integration within the Windows events subsystem. It connects native Windows Event Log subscriptions to osquery's event-publisher model, transforms XML event records into structured property trees, and exposes normalized event fields for subscription matching and downstream event consumers.

The module is composed of four cooperating areas:

- **Native subscription management** through `EvtSubscription`.
- **XML and property-tree parsing** through `WELEvent` and the parsing functions.
- **Background collection and buffering** through `WindowsEventLogParserService`.
- **Event publication and filtering** through `WindowsEventLogPublisher`.

The source files are part of the Windows events implementation in the `osquery-events-windows` module. This module depends directly on the event framework, dispatcher, status handling, system utilities, Boost Property Tree, and the Windows Event Log APIs.

## Scope and Responsibilities

The Event Log module is responsible for the following lifecycle:

1. Receive one or more Windows Event Log channel names from an osquery subscription.
2. Create native Windows Event Log subscriptions for those channels.
3. Receive native event callbacks and retain the XML representation of each event.
4. Parse XML into a Boost property tree.
5. Convert property-tree fields into the normalized `WELEvent` representation when a consumer needs typed event data.
6. Buffer parsed event objects by channel in a background parser service.
7. Create Windows event contexts and decide whether they should be delivered to a subscription.

It does not define the general event-publisher framework. That framework is supplied by the broader osquery events subsystem and is used here through `EventPublisher`, `SubscriptionContext`, and `EventContext`.

## Architecture Overview

```mermaid
flowchart LR
    Config["Windows Event Log subscription"] --> Publisher["WindowsEventLogPublisher"]
    Publisher --> Subscription["EvtSubscription"]
    Subscription --> Native["Windows Event Log API"]
    Native --> Callback["EvtSubscription callback"]
    Callback --> Service["WindowsEventLogParserService"]
    Service --> XML["XML event text"]
    XML --> XMLParser["parseWindowsEventLogXML"]
    XMLParser --> Tree["Boost property tree"]
    Tree --> ChannelStore["Channel-indexed event objects"]
    ChannelStore --> Context["WindowsEventLogEC"]
    Context --> Filter["shouldFire"]
    Filter --> Consumers["osquery event consumers"]
```

`WindowsEventLogPublisher` is the integration boundary. It owns the event-publisher lifecycle, coordinates the parser service, and associates buffered event objects with their originating channel. `EvtSubscription` isolates the Windows callback API from the rest of the module. The parser service provides a runnable boundary so native collection and event processing do not have to occur in the publisher's control path.

## Component Relationships

```mermaid
classDiagram
    class EvtSubscription {
        +create(Ref&, string) Status
        +channel() string
        +getEvents() EventList
        -processEvent(EVT_HANDLE)
    }
    class WELEvent {
        +time_t osquery_time
        +string datetime
        +string source
        +string provider_name
        +string provider_guid
        +string computer_name
        +int64 event_id
        +int64 task_id
        +int64 level
        +int64 pid
        +int64 tid
        +string keywords
        +string data
    }
    class WindowsEventLogParserService {
        +start()
        +stop()
        +addEventList(string, EventList)
        +getChannelEventObjects() ChannelEventObjects
    }
    class WindowsEventLogSubscriptionContext {
        +unordered_set~string~ channel_list
        +vector~double~ character_frequency_map
    }
    class WindowsEventLogEC {
        +string channel
        +PropertyTreeList event_objects
    }
    class WindowsEventLogPublisher {
        +shouldFire(subscription, event) bool
        +configure()
        +tearDown()
        +run() Status
        +cosineSimilarity(string, vector~double~) double
    }
    EvtSubscription --> WindowsEventLogParserService : supplies event XML
    WindowsEventLogParserService --> WindowsEventLogPublisher : returns channel objects
    WindowsEventLogPublisher --> WindowsEventLogSubscriptionContext : matches subscriptions
    WindowsEventLogPublisher --> WindowsEventLogEC : creates event context
    WindowsEventLogPublisher ..> WELEvent : uses normalized event model
```

## Native Subscription Management

### `EvtSubscription`

`EvtSubscription` is a move-inaccessible, heap-owned wrapper around a subscription to one Windows Event Log channel. Its public factory method is:

```cpp
static Status create(Ref& obj, const std::string& channel);
```

The factory returns a `Status` and places the new object in a `std::unique_ptr` alias named `Ref`. This makes subscription construction explicitly fallible and keeps ownership local to the caller.

The class exposes:

- `channel()`, which identifies the subscribed Windows channel.
- `getEvents()`, which returns the collected events as a vector of wide strings.
- A destructor that releases subscription-related resources.

The event payload type is `std::wstring`, matching the wide-character representation used by the Windows Event Log API. The private `processEvent` method handles an individual native event, while `EvtSubscriptionCallbackDispatcher` bridges the Windows callback signature to the class implementation. Copy construction and copy assignment are disabled, which prevents accidental duplication of native subscription state.

### Native Callback Flow

```mermaid
sequenceDiagram
    participant API as Windows Event Log API
    participant Callback as Callback dispatcher
    participant Subscription as EvtSubscription
    participant Service as Parser service
    API->>Callback: Event notification
    Callback->>Subscription: Dispatch event handle
    Subscription->>Subscription: processEvent(event)
    Subscription-->>Service: Collected XML event text
    Service->>Service: Buffer events by channel
```

The header establishes the callback friendship explicitly. This allows the free callback dispatcher to invoke private subscription processing without exposing implementation details as public API.

## Parsing and Normalized Event Data

### XML Parsing

`parseWindowsEventLogXML` accepts a wide-string XML event and populates a Boost `property_tree::ptree`:

```cpp
Status parseWindowsEventLogXML(boost::property_tree::ptree& event_object,
                               const std::wstring& xml_event);
```

The function returns `Status` rather than throwing an error through the module boundary. A successful parse produces a tree that can be stored by the parser service and later consumed by the publisher or a table-specific event consumer.

### Property-Tree Conversion

`parseWindowsEventLogPTree` converts a property tree into the typed `WELEvent` structure:

```cpp
Status parseWindowsEventLogPTree(
    WELEvent& windows_event, const boost::property_tree::ptree& event_object);
```

`WELEvent` separates common Windows Event Log metadata into explicit fields:

| Field group | Fields | Purpose |
| --- | --- | --- |
| Time | `osquery_time`, `datetime` | Machine-readable and formatted event time values. |
| Origin | `source`, `provider_name`, `provider_guid`, `computer_name` | Identifies the event provider and originating computer. |
| Classification | `event_id`, `task_id`, `level`, `keywords` | Describes the event type and severity metadata. |
| Execution | `pid`, `tid` | Identifies the process and thread associated with the event. |
| Payload | `data` | Stores event-specific data that does not fit the common metadata fields. |

The default initialization of numeric fields to zero gives callers a deterministic object state before parsing completes. Parsing remains status-based, so callers can distinguish a populated event from a failed or incomplete conversion.

## Parser Service and Buffering

`WindowsEventLogParserService` derives from `InternalRunnable`, making it a lifecycle-managed background component. Its interface exposes `start()` and `stop()` for worker lifecycle control and `addEventList()` for transferring event batches from subscriptions.

The service organizes data in two aliases:

- `PropertyTreeList`: a vector of parsed event property trees.
- `ChannelEventObjects`: an unordered map from channel name to its property-tree list.

This channel-indexed structure preserves the origin of each event and allows the publisher to construct a `WindowsEventLogEC` containing both the channel and its associated event objects.

```mermaid
flowchart TD
    Batch["Collected event XML batch"] --> Add["addEventList(channel, event_list)"]
    Add --> Parse["Parse XML events"]
    Parse --> Store["Store property trees"]
    Store --> Map["ChannelEventObjects"]
    Map --> Read["getChannelEventObjects()"]
    Read --> EventContext["WindowsEventLogEC"]
```

The header does not prescribe the internal queue or synchronization strategy. Consumers should therefore use the service through its public lifecycle and transfer methods rather than relying on private storage details.

## Publisher Integration

### Subscription Context

`WindowsEventLogSubscriptionContext` extends the event framework's `SubscriptionContext`. It contains:

- `channel_list`, an unordered set of channels selected by the subscription.
- `character_frequency_map`, a vector of floating-point values used by the publisher's similarity calculation.

The publisher is declared as a friend so it can populate or interpret the context while keeping these details out of the generic event framework.

### Event Context

`WindowsEventLogEC` extends `EventContext` and carries:

- `channel`, the channel from which the event originated.
- `event_objects`, a list of Boost property trees representing parsed events.

The shared-pointer alias `WindowsEventLogECRef` provides reference-counted ownership for event contexts passed through the publisher framework.

### Publisher Lifecycle

`WindowsEventLogPublisher` specializes `EventPublisher<WindowsEventLogSubscriptionContext, WindowsEventLogEC>`. Its principal lifecycle methods are:

- `configure()`: configure publisher-specific state.
- `run()`: collect or transfer available events and return a `Status`.
- `shouldFire()`: determine whether an event context satisfies a subscription.
- `tearDown()`: release publisher resources.

The publisher also exposes `cosineSimilarity`, which compares a text buffer with a global character-frequency vector. The presence of `character_frequency_map` in the subscription context indicates that textual similarity is part of the publisher's matching support. The exact matching policy belongs to the implementation of `shouldFire` and is not defined by the declarations alone.

## End-to-End Processing Flow

```mermaid
flowchart TD
    Start["Publisher configured"] --> Channels["Read subscribed channel set"]
    Channels --> Create["Create EvtSubscription per channel"]
    Create --> Subscribe["Subscribe through Windows Event Log API"]
    Subscribe --> Notify["Receive native event notification"]
    Notify --> Capture["Capture wide-string XML event"]
    Capture --> Queue["Send event list to parser service"]
    Queue --> Convert["Convert XML to property tree"]
    Convert --> Group["Group objects by channel"]
    Group --> Publish["Build WindowsEventLogEC"]
    Publish --> Match["Evaluate shouldFire"]
    Match --> Deliver["Deliver matching event"]
    Match --> Discard["Do not deliver nonmatching event"]
    Deliver --> Continue["Continue collecting events"]
    Discard --> Continue
```

The flow has three important representation changes:

1. **Native representation:** Windows event handles and callback notifications.
2. **Transport representation:** wide-string XML retained by `EvtSubscription`.
3. **osquery representation:** property trees and, where needed, typed `WELEvent` values.

## Error Handling and Ownership

The module uses several explicit boundaries to make failure and ownership visible:

- Factory construction returns `Status` instead of exposing partially initialized subscriptions.
- Parsing functions return `Status` for malformed XML or invalid property-tree content.
- Native subscriptions are owned by `std::unique_ptr` through `EvtSubscription::Ref`.
- Publisher event contexts use `std::shared_ptr` aliases.
- Parser and publisher implementation state is hidden behind `std::unique_ptr<PrivateData>`.
- Copying native subscriptions is disabled to avoid duplicating callback handles or channel state.

Callers should check the returned status from subscription creation and parsing operations before using the resulting objects. They should also stop lifecycle-managed services through their public `stop()` method before releasing their owning object.

## Platform and Dependency Boundaries

The Event Log module is Windows-specific and relies on:

- The Windows headers and Windows Event Log API headers `windows.h` and `winevt.h` for native subscription types and callback signatures.
- Boost Property Tree for XML-to-tree conversion and structured event storage.
- The osquery dispatcher for `InternalRunnable` service lifecycle management.
- The osquery event framework for publisher, subscription context, and event context abstractions.
- osquery status and system utility interfaces for consistent error and runtime handling.

The module is one child of the Windows events area. Related Windows event sources in the surrounding module tree include ETW and NTFS event handling; those sources use different operating-system facilities and are not interchangeable with Windows Event Log channels.

## Source Reference

The implementation interfaces documented here are declared in the following repository files:

- [`evtsubscription.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/events/windows/evtsubscription.h)
- [`windowseventlogparser.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/events/windows/windowseventlogparser.h)
- [`windowseventlogparserservice.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/events/windows/windowseventlogparserservice.h)
- [`windowseventlogpublisher.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/events/windows/windowseventlogpublisher.h)

## Maintenance Considerations

When modifying this module, preserve the following contracts:

- Keep native callback handling isolated from publisher matching logic.
- Preserve channel identity while events move from subscriptions to property trees and event contexts.
- Return status information across subscription and parsing boundaries.
- Keep ownership of native resources explicit and non-copyable.
- Treat the property-tree schema and `WELEvent` field names as compatibility surfaces for downstream event consumers.
- Coordinate lifecycle changes across `configure()`, `run()`, and `tearDown()` so subscriptions and the parser service cannot outlive their owning publisher.
