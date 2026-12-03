# Ephemeral Storage

The Ephemeral Storage component implements the built-in `EphemeralDatabasePlugin` in `osquery/database/ephemeral.cpp`. It provides a deterministic, process-local database backend for tests and for operation with persistent storage disabled.

## Data Model

Values are stored in an ordered nested map: the first key is a domain, the second key is a database key, and each value is either an integer or a string. `setUp` replaces the map with an empty instance, so setup and reset discard all prior state.

```mermaid
flowchart TD
    Domain["Domain"] --> Keys["Ordered Key Map"]
    Keys --> String["String Value"]
    Keys --> Integer["Integer Value"]
```

## Operations

- `get` retrieves a string or integer and reports missing domains, missing keys, or type mismatches.
- `put` stores one typed value; `putBatch` stores multiple string pairs.
- `remove` erases one key and is safe when the key is absent.
- `removeRange` validates that the lower bound is not greater than the upper bound, then removes keys inclusively between the bounds.
- `scan` returns ordered keys, optionally filtered by prefix and limited by a nonzero maximum.

The plugin is registered internally as `database/ephemeral`, allowing the core to activate it by name.

## Scan And Range Semantics

The ordered map provides deterministic key traversal. Prefix matching compares the requested prefix with the beginning of each key. A maximum of zero means no explicit limit. Range deletion uses lexical key ordering and includes both endpoints.

```mermaid
flowchart LR
    Request["Database Request"] --> DomainLookup["Find Domain"]
    DomainLookup --> KeyIteration["Iterate Ordered Keys"]
    KeyIteration --> Prefix["Apply Prefix or Range"]
    Prefix --> Limit["Apply Maximum"]
    Limit --> Result["Return Status and Keys"]
```

## Lifecycle And Usage

The Osquery Database core selects this plugin when `disable_database` is enabled and uses it for database-focused tests. The plugin does not persist data, coordinate across processes, or provide crash recovery. It is therefore suitable as a fallback and test double, not as a durable production store.

## Source

The implementation is [ephemeral.cpp](https://github.com/flamingo-stack/osquery/blob/main/osquery/database/ephemeral.cpp).