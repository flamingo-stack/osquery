# Osquery Tables Events Windows

The Osquery Tables Events Windows module adapts PowerShell script activity from the Windows Event Log into osquery event-table rows. Its central component is `PowershellEventSubscriber`, an event subscriber specialized for `WindowsEventLogPublisher`. The subscriber parses structured event payloads, reassembles fragmented Script Block Logging messages, generates rows, and expires incomplete or stale state.

This module is Windows-specific and is implemented in [`osquery/tables/events/windows/powershell_events.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/events/windows/powershell_events.h). The header defines the subscriber contract and its in-memory processing model; concrete event registration and table wiring are outside the supplied component.

## Purpose And Scope

The module provides the event-processing layer for PowerShell script messages. It is responsible for:

- Subscribing to Windows Event Log events through `WindowsEventLogPublisher`.
- Parsing event payloads into normalized `Context::ScriptMessage` values.
- Grouping message fragments by Script Block ID.
- Reconstructing complete script content when multiple event messages belong to one script block.
- Converting reconstructed messages into osquery rows.
- Retaining rows for delivery through the event-subscriber pipeline.
- Tracking invalid and expired events for operational visibility.

The supplied code does not define the Windows Event Log publisher, the generic event-subscriber framework, the final table schema, or the event-provider registration. Those responsibilities belong to the surrounding osquery event infrastructure.

## Architectural Position

`PowershellEventSubscriber` is a consumer in the Windows event pipeline. The publisher supplies event objects and subscription context; the subscriber maintains assembly state and emits rows. The generic event framework owns subscriber lifecycle and delivery semantics.

```mermaid
flowchart LR
    WinLog["Windows Event Log"] --> Publisher["WindowsEventLogPublisher"]
    Publisher --> Subscriber["PowershellEventSubscriber"]
    Subscriber --> Parse["Parse Script Message"]
    Parse --> State["Context Script State"]
    State --> Rows["Generated osquery Rows"]
    Rows --> Framework["Event Subscriber Framework"]
```

### Component Responsibilities

| Component | Responsibility | Relationship To This Module |
| --- | --- | --- |
| `PowershellEventSubscriber` | Owns PowerShell event subscription, parsing, assembly, row generation, and expiration hooks | Primary module component |
| `Context` | Holds transient state for one subscriber instance | Nested state container |
| `Context::ScriptMessage` | Represents one parsed or reconstructed message fragment | Input to row generation |
| `WindowsEventLogPublisher` | Supplies Windows Event Log events | Base publisher type for the subscriber |
| `EventSubscriber` | Provides the generic subscription and callback contract | Base class of `PowershellEventSubscriber` |
| `Row` | Carries normalized event data to osquery | Output type from the event pipeline |

## Class And Data Model

The class publicly exposes lifecycle methods, the event callback, state types, and static processing helpers. Implementation details are hidden behind `PrivateData`, allowing the subscriber to keep private runtime state without exposing its representation in the public header.

```mermaid
classDiagram
    class EventSubscriber
    class WindowsEventLogPublisher
    class PowershellEventSubscriber {
        +PowershellEventSubscriber()
        +~PowershellEventSubscriber()
        +Status init()
        +Status Callback(ECRef event, SCRef subscription)
        +Status generateRow(Row row, ScriptMessageList messages, vector~double~ map)
        +Status parseScriptMessageEvent(optional~ScriptMessage~ message, ptree event)
        +Status processEventObject(Context context, ptree event)
        +Status processEventExpiration(Context context)
        -unique_ptr~PrivateData~ d_
    }
    class Context {
        +vector~double~ character_frequency_map
        +unordered_map~ScriptBlockID, ScriptMessageList~ script_state_map
        +vector~Row~ row_list
        +time_t last_event_expiration_time
        +size_t invalid_event_count
        +size_t expired_event_count
    }
    class ScriptMessage {
        +size_t expected_message_count
        +size_t message_number
        +ScriptBlockID script_block_id
        +string message
        +time_t osquery_time
        +string event_time
        +string script_path
        +string script_name
    }
    EventSubscriber <|-- PowershellEventSubscriber
    WindowsEventLogPublisher ..> PowershellEventSubscriber : publishes events
    PowershellEventSubscriber *-- Context : owns processing context
    Context *-- ScriptMessage : groups fragments
    PowershellEventSubscriber --> Row : generates
```

### Context

`Context` is the subscriber's mutable assembly and output state:

- `character_frequency_map` stores a vector of frequency values used by `generateRow`. The header does not specify the scoring or normalization algorithm; that behavior is defined by the implementation.
- `script_state_map` groups `ScriptMessage` values by `ScriptBlockID`. Each key represents one script block under reconstruction.
- `row_list` stores rows generated during processing until the surrounding event framework consumes them.
- `last_event_expiration_time` records expiration activity so stale-message cleanup can be scheduled or throttled.
- `invalid_event_count` counts events that cannot be accepted as valid PowerShell messages.
- `expired_event_count` counts message or script-block state removed because it exceeded its retention window.

### ScriptMessage

`ScriptMessage` is the normalized representation of a PowerShell event fragment. Its fields support both reconstruction and output generation:

- `expected_message_count` identifies how many fragments are expected for the script block.
- `message_number` identifies this fragment's position.
- `script_block_id` is the grouping key used by `script_state_map`.
- `message` contains the fragment text.
- `osquery_time` records the osquery-side event time as `std::time_t`.
- `event_time` retains the event-provided time representation.
- `script_path` and `script_name` identify the script when that information is present in the event.

`ScriptMessageList` is an ordered vector of these fragments. The ordering and completeness checks are applied by the implementation before a row is generated.

## Event Processing Flow

The callback is the entry point from the publisher. It delegates event interpretation to the static processing functions, while `Context` carries state across callbacks.

```mermaid
flowchart TD
    Start["Publisher invokes Callback"] --> Object["Receive event object"]
    Object --> Parse["parseScriptMessageEvent"]
    Parse --> Valid{{"Message valid?"}}
    Valid -->|"No"| Invalid["Increment invalid_event_count"]
    Valid -->|"Yes"| Group["Group by Script Block ID"]
    Group --> Complete{{"All fragments available?"}}
    Complete -->|"No"| Retain["Retain partial state"]
    Complete -->|"Yes"| Generate["generateRow"]
    Generate --> Queue["Append row to row_list"]
    Retain --> Expire["processEventExpiration"]
    Queue --> Expire
    Invalid --> Expire
    Expire --> Expired{{"State expired?"}}
    Expired -->|"Yes"| Count["Increment expired_event_count"]
    Expired -->|"No"| Return["Return Status"]
    Count --> Return
```

### Initialization

`init()` overrides the generic subscriber initialization contract. It is the point at which the subscriber can establish its event subscription, initialize private data, and prepare the character-frequency state used during row generation. The exact subscription identifiers and initialization behavior are not present in the supplied header.

### Callback Handling

`Callback(const ECRef& event, const SCRef& subscription)` receives an event and the subscription that matched it. The callback has access to the subscriber's private state and its `Context`, enabling it to:

1. Identify the event payload associated with the subscription.
2. Parse the payload into an optional `ScriptMessage`.
3. Reject malformed or unsupported payloads without inserting partial data into the state map.
4. Add valid fragments to the correct Script Block ID group.
5. Generate a row when the group is complete.
6. Apply expiration processing and return a `Status`.

### Parsing

`parseScriptMessageEvent` accepts a Boost Property Tree event and writes an optional `ScriptMessage`. The optional result makes the distinction between a successfully recognized event and an event that should be ignored or counted as invalid explicit at the API boundary.

The parser is expected to populate message-count metadata, script identity, timestamps, and script text. Since the header does not enumerate event-property names, consumers should treat the event schema as an implementation detail and validate it against the corresponding Windows Event Log provider configuration.

### Reassembly

`processEventObject` accepts a `Context` and an event property tree. It coordinates parsing and state mutation. Fragments are grouped by `script_block_id` in `script_state_map`, then evaluated against `expected_message_count` and `message_number`.

A complete group can be passed to `generateRow`. An incomplete group remains in memory until later fragments arrive or expiration removes it. This design prevents a single fragmented Windows Event Log record from being exposed as a misleading complete script row.

### Row Generation

`generateRow` accepts a row reference, a list of script messages, and the character-frequency map. It returns a `Status`, allowing failures in reconstruction or normalization to propagate through the event pipeline.

The method is the boundary between event-specific data and osquery's generic row representation. It should be treated as the canonical place for combining ordered fragments and adding script metadata to the output row. The supplied declaration does not expose the output column names, so this document does not assume a table schema that is not present in the source component.

### Expiration

`processEventExpiration` performs cleanup of retained state. Expiration is important because a missing final fragment must not keep a Script Block ID in memory indefinitely. The context provides two counters for this path:

- `last_event_expiration_time` supports time-based cleanup coordination.
- `expired_event_count` records state removed by cleanup.

Expiration should preserve valid completed rows while removing only stale incomplete state according to the implementation's retention policy.

## Status And Error Handling

All major operations return `Status` rather than exposing exceptions in the public API. The expected handling model is:

```mermaid
stateDiagram-v2
    [*] --> Received
    Received --> Parsed: event recognized
    Received --> Invalid: event rejected
    Parsed --> Accumulating: fragments incomplete
    Parsed --> Complete: fragments complete
    Accumulating --> Expired: retention exceeded
    Complete --> RowGenerated: row generation succeeds
    Complete --> Failed: row generation fails
    Invalid --> [*]
    Expired --> [*]
    RowGenerated --> [*]
    Failed --> [*]
```

Invalid input is represented both by a non-success status or an empty optional parse result, depending on the processing stage. The counters in `Context` provide diagnostic signals without changing the event payload. Callers should inspect returned statuses and avoid treating a partially populated context as a successful row.

## Runtime Characteristics

### Memory Use

The principal memory cost is the `script_state_map`, which retains message fragments until completion or expiration. Memory usage increases with:

- The number of concurrently active Script Block IDs.
- The number of fragments per script block.
- The size of each script fragment.
- The duration of the expiration window.

`row_list` also retains generated rows until the event framework drains them. Deployments processing high-volume PowerShell logging should monitor both event throughput and retained state.

### Ordering And Completeness

Fragment metadata exists specifically because event delivery may require reconstruction. The implementation must not assume that receiving a fragment means the entire script block is available. It should use the message number and expected count to determine completeness and preserve the order needed for row generation.

### Time Fields

The model carries both `osquery_time` and `event_time`. These fields allow the generated row to distinguish the local osquery observation time from the timestamp encoded by the Windows event. Consumers should preserve that distinction when querying or forwarding event data.

## Integration Dependencies

The module has two direct framework dependencies visible in the header:

- `osquery/events/eventsubscriber.h` supplies the generic `EventSubscriber` base class, event and subscription reference types, status handling, and row-oriented subscriber contract.
- `osquery/events/windows/windowseventlogpublisher.h` supplies the Windows Event Log publisher type used as the subscriber's event source.

It also uses Boost Optional and Boost Property Tree for optional parse results and structured event input, and the C++ standard library for timestamps, strings, vectors, hash maps, smart pointers, and sizes.

The broader module tree identifies `osquery-events-windows` as the platform event source package. Its ETW, NTFS, and Windows Event Log components are separate from this table subscriber. This module specifically consumes the Windows Event Log publisher abstraction rather than directly implementing ETW or NTFS collection.

## Operational Guidance

When diagnosing missing PowerShell rows, inspect the processing stages in this order:

1. Confirm that Windows Event Log delivery reaches the subscriber.
2. Check whether `invalid_event_count` increases, which indicates a payload or schema problem.
3. Check whether `script_state_map` retains fragments without reaching the expected message count.
4. Check `expired_event_count` for incomplete script blocks whose remaining fragments never arrived.
5. Check row-generation status failures after a complete fragment group is assembled.
6. Compare `event_time` with `osquery_time` to identify clock or delivery-latency issues.

Because the supplied component is a header-only contract, exact provider names, event identifiers, retention intervals, and output columns must be taken from the implementation and the active Windows Event Log configuration rather than inferred from this interface.

## Testing Considerations

Tests for this module should cover the state transitions implied by the public helpers:

- A valid single-message event produces one generated row.
- A multi-message script block is grouped by Script Block ID and reassembled in message-number order.
- Fragments for different Script Block IDs do not mix.
- Missing, duplicated, or out-of-range message metadata is rejected or handled according to the implementation policy.
- Invalid events increment `invalid_event_count` and do not create a row.
- Incomplete state is eventually removed by `processEventExpiration`.
- Expired state increments `expired_event_count`.
- Timestamp fields remain distinguishable in the generated row.
- `generateRow` propagates failure statuses without publishing a partial row.
- Initialization and destruction do not leave publisher subscriptions or private state behind.

## Limitations Of This Reference

This documentation is based on the supplied declaration of `PowershellEventSubscriber`, `Context`, and `ScriptMessage`. It describes the observable contracts and data flow without assigning undocumented event IDs, row column names, registry settings, retention durations, or provider-specific property names. Those details require the corresponding implementation and configuration sources.
