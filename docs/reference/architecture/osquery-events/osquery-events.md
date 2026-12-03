# Osquery Events

The Osquery Events module provides the common publish/subscribe runtime used by event-backed tables. It coordinates event publishers, event subscribers, subscriptions, callbacks, persistent event rows, expiration, query-time retrieval, and shutdown. Platform-specific modules such as the Darwin, Linux, and Windows event implementations build on these common contracts.

The module is intentionally split between event production and event consumption:

- **Publishers** own operating-system event sources and their run loops.
- **Subscriptions** describe which events a subscriber wants and which callback should receive them.
- **Subscribers** transform callback data into osquery rows and expose those rows through virtual tables.
- **The Event Factory** registers, configures, starts, discovers, and stops publishers and subscribers.
- **Path Sets** provide thread-safe matching for filesystem-style subscription paths.

## Architecture Overview

```mermaid
flowchart LR
    Config["Events Configuration"] --> Factory["Event Factory"]
    Schedule["Scheduled Queries"] --> Factory
    Factory --> Publisher["Event Publisher"]
    Publisher --> Subscription["Subscription"]
    Subscription --> Callback["Event Callback"]
    Callback --> Subscriber["Event Subscriber"]
    Subscriber --> Database["Event Backing Store"]
    Query["SQL Query"] --> Subscriber
    Subscriber --> Rows["Virtual Table Rows"]
    PathSet["Patterned Path Set"] --> Subscription
```

The common module does not define a single operating-system event source. Instead, each platform publisher supplies its own `setUp`, `run`, and teardown behavior, while the common factory and subscriber machinery provide lifecycle and storage semantics.

## Core Responsibilities

### Event Factory

`osquery.osquery.events.eventfactory::SubscriberExpirationDetails` supports the `EventFactory` implementation in `osquery/events/eventfactory.cpp`. The factory is the process-wide registry and lifecycle coordinator for event publishers and subscribers.

Its responsibilities include:

- Maintaining one event factory instance through `EventFactory::getInstance()`.
- Registering publishers by their unique type and subscribers by their unique name.
- Validating that registered plugins have the expected dynamic type and identity.
- Applying the `events` configuration parser, including explicit subscriber enable and disable lists.
- Running subscriber setup before subscriber initialization.
- Preparing publishers before their run loops start.
- Creating one thread per active publisher through `delay()`.
- Stopping publishers, joining or detaching their threads, and clearing registries in `end()`.
- Forwarding serialized events to configured logger plugins.
- Reconfiguring subscriber expiration and query accounting when configuration changes.

The `disable_events` flag is a global safety switch. When enabled, publishers are not initialized or threaded, subscribers are placed into a paused state, and the publisher run entrypoint returns successfully without starting event processing.

### Publisher Lifecycle

A publisher is registered with `registerEventPublisher`. Registration rejects invalid plugin types and duplicate publisher types. When events are enabled, the publisher is torn down if it had already been initialized, then configured with `setUp`.

`delay()` creates a thread for each publisher that did not enter an ending state. Each thread invokes `EventFactory::run` with the publisher type. The run loop:

1. Resolves the publisher from the registry.
2. Rejects missing publishers and attempts to restart an already-started publisher.
3. Marks the publisher as started and running.
4. Repeatedly calls the publisher's `run` method until it reports failure or is marked as ending.
5. Applies a short interruptible pause between iterations.
6. Tears down the publisher and returns it to the `EVENT_NONE` state.

A publisher failure ends its run loop but does not by itself remove the publisher from the factory. This allows remaining lifecycle and statistics handling to complete consistently.

```mermaid
stateDiagram-v2
    [*] --> Registered
    Registered --> Setup: setUp
    Setup --> Running: run loop starts
    Setup --> Ending: setup failure
    Running --> Running: publisher run succeeds
    Running --> Ending: stop or failure
    Ending --> TornDown: tearDown
    TornDown --> [*]
```

### Subscriber Lifecycle

`EventSubscriberPlugin` in `osquery/events/eventsubscriberplugin.h` is the common subscriber base. It combines the osquery plugin interface with the event subscription interface and provides the storage behavior required by event-backed tables.

During registration, the factory:

1. Verifies the plugin is an `EventSubscriberPlugin`.
2. Requires a non-empty subscriber name.
3. Applies explicit configuration overrides.
4. Tears down an existing subscriber state when re-registering.
5. Calls subscriber setup so the implementation can decide whether it is available.
6. Calls `init()` when events are enabled and the subscriber is not disabled.
7. Stores the subscriber in the factory registry.
8. Marks the subscriber as running, paused, or failed.

Subscribers may default themselves to disabled before initialization. This is useful when an event source is expensive, unavailable, or requires an explicit configuration opt-in.

The subscriber's `init()` method is the intended place to create subscriptions. At that point, the factory has already prepared the relevant publisher. A subscriber should not create subscriptions in its constructor because publisher setup is not guaranteed at construction time.

## Subscription Model

`osquery.osquery.events.subscription::Subscription` is the common binding between a subscriber and a publisher. It contains:

- `subscriber_name`, identifying the subscriber that owns the request.
- `context`, an event-type-specific `SubscriptionContext`.
- `callback`, an `EventCallback` that receives an event context and the subscription context.

The callback returns an osquery `Status`, allowing event-specific processing to report success or failure. A publisher must retain every subscription added to it because subscriptions define the active scope of the event source.

Subscriptions are normally created through `Subscription::create` and registered with `EventFactory::addSubscription`. The factory resolves the publisher by type and delegates the subscription to that publisher. An unknown publisher produces a failure status rather than silently dropping the subscription.

```mermaid
sequenceDiagram
    participant Subscriber as "Event Subscriber"
    participant Factory as "Event Factory"
    participant Publisher as "Event Publisher"
    participant Callback as "Event Callback"

    Subscriber->>Factory: Create and add subscription
    Factory->>Publisher: Register subscription
    Publisher->>Publisher: Monitor scoped event source
    Publisher->>Callback: Deliver matching event
    Callback->>Subscriber: Add event rows
```

## Subscriber Event Storage

The subscriber base class turns asynchronous callbacks into queryable table rows. `addBatch` accepts a collection of rows and writes them to the subscriber's backing database. The deprecated single-row `add` method remains available for compatibility, but new implementations should group rows and use `addBatch`.

Each subscriber owns a `Context` containing:

- A database namespace that separates publisher and subscriber data.
- An event index and its mutex.
- The time of the last query.
- An atomic identifier for the last stored event.

The namespace prevents indexing collisions between different publisher and subscriber pairs. Event identifiers are storage identifiers; they are distinct from publisher event context identifiers, which represent events observed by the publisher.

The storage path is organized around time and event identifiers. `generateEventDataIndex` reconstructs an index from the database, while `setOptimizeData`, `getOptimizeData`, and `timeFromRecord` support optimized traversal. `generateRows` walks the time-bounded records and yields rows to the table layer.

At query time, `genTable` uses the `QueryContext` to select a time window. Rows are returned only when their event timestamps fall within the requested inclusive bounds. The `GenerateRowsResult` structure carries the traversal endpoint, including whether iteration reached the end, the last event time, and the last event identifier.

```mermaid
flowchart TD
    Event["Publisher Event"] --> Convert["Subscriber Callback Converts Event"]
    Convert --> Batch["addBatch Rows"]
    Batch --> Index["Time and Event Index"]
    Index --> Store["Database Namespace"]
    Query["Query Context Time Window"] --> Generate["generateRows"]
    Store --> Generate
    Generate --> Yield["Yield Matching Rows"]
```

## Expiration and Capacity Management

Event data is temporary by design. The subscriber exposes configurable expiration and batch limits through `getEventsExpiry` and `getEventBatchesMax`. Implementations can override these methods, while the default behavior reads the corresponding event flags.

The subscriber provides separate mechanisms for:

- Expiring old event batches with `expireEventBatches`.
- Removing excess batches with `removeOverflowingEventBatches`.
- Tracking the oldest optimized time through `getExpireTime`.
- Recording which scheduled queries use the subscriber.
- Avoiding expiration that would remove data before a scheduled query can read it.

During `EventFactory::configUpdate`, the factory scans scheduled queries and extracts event-backed tables. For every referenced subscriber it records the largest query interval and the number of queries using that table. It then derives a minimum expiration window, rounds it to a minute boundary, and applies it to the subscriber. This couples retention to actual query scheduling instead of treating expiration as an isolated publisher setting.

The subscriber also tracks query execution through `setExecutedQuery` and can determine whether all configured queries have run with `executedAllQueries`. These counters support optimization and safe expiration decisions.

## Path Matching

`osquery.osquery.events.pathset::Compare` is the comparison component used by `PathSet` in `osquery/events/pathset.h`. `PathSet` is a thread-safe multiset for filesystem-style paths and patterns.

The `patternedPath` policy supports:

- Exact path components.
- `*` as a single-component wildcard.
- `**` as a recursive wildcard.

Patterns are tokenized by path separators. A recursive wildcard produces multiple virtual paths so that both the prefix and recursive form can be searched. The comparator treats wildcard components as equivalent for ordering and matching, while ordinary components use lexical comparison.

`PathSet::insert` normalizes a pattern into virtual paths before inserting it. `find` creates a concrete path and checks it under a read lock. `clear` and `empty` use the corresponding write and read locks. This makes subscription path matching safe while publishers and subscribers operate concurrently.

```mermaid
flowchart LR
    Pattern["Configured Path Pattern"] --> Tokenize["Tokenize Path"]
    Tokenize --> Variants["Create Virtual Paths"]
    Variants --> Set["Thread-Safe Multiset"]
    EventPath["Observed Event Path"] --> Concrete["Create Concrete Path"]
    Concrete --> Set
    Set --> Match["Match or Reject"]
```

## Configuration and Reconfiguration

The `events` configuration parser can explicitly enable or disable named subscribers. During registration, enable entries are applied first and disable entries are applied afterward as the final override. A subscriber that fails setup is disabled and recorded as failed when registration returns an error.

`configUpdate` also reconfigures the event subscriber and event publisher registries after recalculating expiration settings. Subscriber configuration occurs before publisher configuration so consumers are prepared before event sources resume producing data.

When a configuration update removes a subscriber or publisher, the factory provides explicit deregistration methods. Subscriber deregistration tears down the subscriber and removes it from the registry. Publisher deregistration marks the publisher as ending, stops it when necessary, and tears down publishers whose run loop has not started.

## Concurrency and Shutdown

The factory registry is protected by a recursive mutex. Publisher and subscriber lookup, registration, deregistration, and enumeration take the factory lock as appropriate. Subscriber storage uses separate mutexes for event identifiers, event records, query records, and the event index.

Shutdown proceeds in two phases:

1. `end` deregisters every publisher and requests that active publisher threads stop.
2. Threads are joined or detached according to the caller's `join` argument, then the factory clears thread, publisher, and subscriber state.

Publishers that are already running perform their final teardown in the event thread after the ending state is observed. This avoids destroying publisher state while its run loop is still active.

## Operational Behavior

The module exposes the following observable behavior to the rest of osquery:

- Publisher types and subscriber names can be enumerated for diagnostics.
- Subscription counts can be queried per publisher.
- Event counts can be queried per subscriber.
- Events can be forwarded to registered logger plugins.
- Unknown publisher and subscriber names are reported through error logging and failure statuses.
- Event processing can be disabled globally without changing table or plugin registration code.

The common module therefore acts as the coordination layer for platform event modules and event-backed tables. Platform implementations supply event contexts and operating-system integration; this module supplies lifecycle, subscription binding, retention, indexing, matching, and query-time delivery.

## Core Components

| Component | Source | Responsibility |
| --- | --- | --- |
| `SubscriberExpirationDetails` | `osquery/events/eventfactory.cpp` | Collects schedule-derived expiration and query-count data for each subscriber. |
| `Context` | `osquery/events/eventsubscriberplugin.h` | Holds subscriber database namespace, event index, synchronization, and identifier state. |
| `GenerateRowsResult` | `osquery/events/eventsubscriberplugin.h` | Reports the progress and endpoint of time-bounded event-row generation. |
| `Compare` | `osquery/events/pathset.h` | Orders wildcard-aware paths for thread-safe path matching. |
| `Subscription` | `osquery/events/subscription.h` | Binds a subscriber name, publisher-specific context, and event callback. |

## Integration Boundaries

The Osquery Events module depends on the following internal contracts represented in the supplied module tree:

- The core plugin and table interfaces provide plugin registration and row-yield behavior.
- The database module provides the persistent or ephemeral backing store used for event rows.
- The configuration module supplies event settings and scheduled-query metadata.
- The SQL module identifies event-backed virtual tables in scheduled queries.
- Logger plugins receive forwarded event payloads.
- Platform event modules implement publishers and event contexts for Darwin, Linux, and Windows.
- Event table modules implement subscribers that expose platform events through SQL tables.

These boundaries allow the common event runtime to remain platform-neutral while still supporting native event sources and platform-specific table schemas.

## Design Guidance

When implementing a new event subscriber:

1. Give it a stable, non-empty plugin name.
2. Implement `getType` so the factory can resolve its publisher.
3. Create subscriptions from `init`, not from the constructor.
4. Convert callback data into rows and prefer `addBatch`.
5. Include the event occurrence time in each row so time-window queries and expiration work correctly.
6. Use a subscriber-specific context and avoid sharing mutable state without synchronization.
7. Decide whether the subscriber should be enabled by default.
8. Validate expiration and batch limits against the schedule that consumes the table.

When implementing a new event publisher:

1. Return a stable, unique publisher type.
2. Perform capability checks and native resource setup in `setUp`.
3. Make `run` interruptible and honor the ending state.
4. Track every accepted subscription.
5. Release native resources in `tearDown`.
6. Return meaningful `Status` values so the factory can distinguish setup and runtime failures.
