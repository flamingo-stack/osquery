# Osquery Extensions

The Osquery Extensions module provides the process-to-process extension API used to add registries and plugins to osquery without placing their implementation in the core binary. It manages extension discovery, registration, routing, SQL delegation, health monitoring, lifecycle control, and the platform transport used by the Thrift service.

The module is implemented by four files:

- `osquery/extensions/extensions.h` and `extensions.cpp` provide public lifecycle helpers, autoloading, socket management, SQL forwarding, and watcher services.
- `osquery/extensions/interface.h` and `interface.cpp` define the transport-independent API, registry and metadata models, runner classes, clients, registration rules, and UUID allocation.
- `osquery/extensions/impl_thrift.cpp` adapts those APIs to Apache Thrift and platform transports.

The implementation supports Unix domain sockets on Linux and macOS and named pipes on Windows. The module is not an independent application: the osquery core starts the extension manager, while extension processes register themselves and expose their registry routes through it.

## Purpose and Scope

An osquery extension is a separate process that can expose tables, configuration plugins, logger plugins, distributed-query plugins, or other registry-backed functionality. The Osquery Extensions module supplies the control plane for that process boundary:

1. The core starts an extension manager endpoint.
2. An extension connects to the manager and advertises metadata and registry routes.
3. The manager assigns a transient route UUID and publishes the routes into the registry factory.
4. Calls matching those routes are forwarded to the extension endpoint.
5. Watchers detect unavailable sockets and remove stale routes.
6. Extensions can delegate SQL and column metadata requests back to core.

The module also protects autoloading with platform-specific file suffix and filesystem-permission checks, unless the shell-only development flag explicitly bypasses those checks.

## Architecture Overview

```mermaid
flowchart LR
    Core["osquery Core"] --> Manager["Extension Manager"]
    Manager --> Registry["Registry Factory"]
    Registry --> Routes["Extension Route Table"]
    Manager --> ExtA["Extension A"]
    Manager --> ExtB["Extension B"]
    Routes --> ExtA
    Routes --> ExtB
    ExtA -->|"SQL and metadata requests"| Manager
    ExtB -->|"SQL and metadata requests"| Manager
```

The manager listens on the configured manager socket. Each registered extension receives a distinct socket derived from the manager path and its `RouteUUID`. Route UUID zero represents the manager or core endpoint; nonzero UUIDs identify extension routes.

## Component Responsibilities

### Extension Metadata and Public Helpers

`ExtensionInfo` stores the externally visible identity of an extension:

- `name` identifies the extension and is used to reject duplicate registrations.
- `version` identifies the extension release.
- `sdk_version` identifies the SDK used to build it.
- `min_sdk_version` declares the oldest compatible SDK boundary.

The `ExtensionList` map associates this metadata with a transient `RouteUUID`. `getExtensionSocket` converts a UUID and manager path into the endpoint used for calls. The manager itself is represented as UUID zero when extension lists are returned to callers.

The public helpers in `extensions.h` include:

- `startExtensionManager` to start the manager server and its watcher.
- `startExtension` to register an extension, obtain its UUID, synchronize core options, and start its server.
- `getExtensions` to enumerate active extensions.
- `pingExtension` to perform a connectivity check.
- `callExtension` to invoke a registry item on a selected route.
- `loadExtensions` to read and validate autoload entries.
- `applyExtensionDelay` to retry an operation until the configured extension timeout.
- `initShellSocket` to select a user-local shell endpoint when the default socket could collide.

### Transport-Independent API

`ExtensionAPI` defines the common operations implemented by both sides of the connection:

- `ping` checks liveness and carries the extension UUID in the status code.
- `call` invokes a registry item with a `PluginRequest` and returns a `PluginResponse`.
- `shutdown` requests graceful termination.

`ExtensionManagerAPI` adds manager-only operations:

- Enumerate registered extensions.
- Return a snapshot of osquery flags as `OptionList`.
- Register or deregister a route broadcast.
- Execute SQL in core.
- Return SQL column metadata.

`ExtensionInterface` contains the server-side behavior for ordinary extensions. It resolves registry aliases locally before calling the registry factory and requests process shutdown through osquery's shutdown mechanism. `ExtensionManagerInterface` adds synchronized extension metadata, duplicate-name detection, SDK compatibility checks, route publication, route cleanup, and SQL delegation.

### Thrift Adapter

`ExtensionManagerHandler` and the internal `ExtensionHandler` translate between Thrift-generated structures and osquery's native API types. The adapter performs the following translations:

- Thrift extension metadata to `ExtensionInfo`.
- Thrift option maps to `OptionList`.
- Thrift request maps to `PluginRequest`.
- Thrift response rows map to `PluginResponse` or `QueryData`.
- Native `Status` values map to `ExtensionCode`, status messages, and UUIDs.

`ImplExtensionRunner` owns the Thrift server, processor, transport, and listening-state event handler. `ImplExtensionClient` owns the client transport and either an extension client or an extension-manager client.

Apache Thrift uses buffered transports and a binary protocol. On Windows, the implementation uses named pipes and applies a security descriptor granting access to the system, administrators, and the current user when that identity can be determined. On non-Windows platforms, it uses server and client socket transports.

### Runner and Client Lifecycle

`ExtensionRunnerInterface` hides transport-specific server construction behind `init`, `connect`, `serve`, and stop operations. `ExtensionManagerRunner` creates the manager endpoint, while `ExtensionRunner` creates an endpoint for a registered extension.

`ExtensionClient` is used for calls to an extension endpoint. `ExtensionManagerClient` extends it with manager operations such as registration, options, enumeration, SQL, and deregistration. Both clients configure send and receive timeouts; Windows named pipes do not expose the socket timeout operations used by POSIX transports.

### Watchers

`ExtensionWatcher` runs inside an extension and checks whether the manager remains available. When configured as fatal, it requests extension shutdown if the manager disappears or the extension is no longer registered.

`ExtensionManagerWatcher` runs inside the manager and checks every registered extension. It tolerates the initial absence of a socket during the autoload timeout, then removes the route broadcast after repeated failures. When its service is interrupted, it sends shutdown requests to known extension endpoints.

This two-sided design prevents both stale routes in core and orphaned extension processes.

## Registration and Routing Flow

```mermaid
sequenceDiagram
    participant Core as "osquery Core"
    participant Manager as "Extension Manager"
    participant Extension as "Extension Process"
    participant Registry as "Registry Factory"

    Core->>Manager: Start manager endpoint
    Extension->>Manager: Register metadata and registry routes
    Manager->>Registry: Add broadcast and validate routes
    Registry-->>Manager: Assign transient RouteUUID
    Manager-->>Extension: Return UUID and core options
    Extension->>Extension: Start UUID-specific Thrift server
    Core->>Registry: Resolve registry item
    Registry->>Extension: Forward call by RouteUUID
    Extension-->>Registry: Return plugin response
```

Registration fails when the extension name is already present, the advertised SDK is below the currently enforced compatibility boundary, or the route broadcast cannot be added. UUID allocation is guarded by a mutex-backed set so active UUIDs are not reused.

The manager's `refresh` method compares tracked UUIDs with registry route UUIDs. Routes that no longer exist are removed from the metadata map. Deregistration removes both the registry broadcast and the metadata entry, then releases the UUID.

## SQL Delegation

Extensions do not directly access the core SQLite implementation. `ExtensionManagerInterface::query` delegates SQL to `osquery::query`, and `getQueryColumns` delegates to core column discovery. The Thrift manager handler copies returned rows into the wire response.

`ExternalSQLPlugin` provides the reverse direction: when a core SQL operation targets an external extension-backed path, it uses `ExtensionManagerClient` to send the query or column request to the manager. Column metadata is converted from response maps into osquery `TableColumns` tuples.

This separation keeps SQLite ownership in core while allowing extensions to participate in SQL-backed workflows.

## Autoloading and Safety

Autoloading is controlled by the `extensions_autoload` file and several flags:

| Flag | Purpose |
| --- | --- |
| `disable_extensions` | Disables the extension API and autoloading. |
| `extensions_socket` | Manager socket or named-pipe path. |
| `extensions_autoload` | Newline-delimited file or directory list for autoloading. |
| `extensions_timeout` | Maximum wait for extension initialization and required extensions. |
| `extensions_interval` | Delay between watcher connectivity checks. |
| `extensions_require` | Comma-separated extension names that must become available. |
| `extension` | Shell-only single-extension development override. |

For normal autoloading, each candidate is trimmed, rejected when empty or commented, checked for existence, checked for safe parent and file permissions, and checked against the platform suffix list:

- Linux and macOS: `.ext`
- Windows: `.ext` or `.exe`

Directories are scanned recursively through the filesystem helpers, but directories themselves are not loaded as binaries. Validated paths are returned as a set, eliminating duplicate entries.

The `extension` shell flag intentionally bypasses the safety check for development workflows. This behavior should not be treated as a production loading path.

## Socket and Transport Model

```mermaid
flowchart TD
    Config["Configured manager path"] --> ManagerSocket["Manager endpoint"]
    ManagerSocket --> UUID["Assigned RouteUUID"]
    UUID --> ExtensionSocket["Manager path plus UUID"]
    ExtensionSocket --> Server["Extension Thrift server"]
    Server --> Watcher["Extension watcher"]
    ManagerSocket --> ManagerWatcher["Manager watcher"]
    ManagerWatcher --> ExtensionSocket
```

Before starting a manager, `startExtensionManager` checks that the endpoint is usable and removes stale paths where supported. Before starting an extension, `startExtension` confirms that the manager endpoint is active, registers the extension, and verifies that its UUID-specific socket can be used.

The shell path initializer avoids collisions by selecting a home-directory socket on POSIX systems or a shell named pipe on Windows. If the path is already active or cannot be used, it appends a random suffix.

## Failure Handling and Timeouts

`applyExtensionDelay` repeatedly invokes a predicate at a 20 millisecond cadence until it succeeds, shutdown is requested, the predicate asks to stop, or the configured timeout expires. The timeout is expressed in seconds by the flag and converted to milliseconds internally, with a minimum wait sufficient for several initialization attempts.

Failure behavior depends on the operation:

- A failed manager or extension ping returns a failed `Status`.
- A fatal extension watcher requests process shutdown when the manager is gone.
- The manager watcher removes routes after repeated extension failures.
- A missing required extension causes manager startup to fail after the wait period.
- Thrift exceptions are converted to failed statuses with a descriptive message.
- Shutdown waits for a server to reach its listening state before stopping it, avoiding a stop race during startup.

## Platform Considerations

The protocol and native API are shared across platforms, while endpoint creation is platform-specific. Windows uses named pipes and cannot apply the POSIX receive and send timeout methods. POSIX platforms use socket paths and clean up stale UUID-suffixed paths before server startup and after manager shutdown.

The extension binary suffix policy, shell socket naming, permission checks, and current-user access rules are therefore part of the platform boundary rather than separate extension implementations.

## Operational Sequence

A typical manager and extension lifecycle is:

1. Core evaluates `disable_extensions` and starts the manager if extensions are enabled.
2. The manager creates its endpoint, starts `ExtensionManagerWatcher`, and starts `ExtensionManagerRunner`.
3. The manager waits for entries listed by `extensions_require`, if any.
4. Autoload processing returns safe extension binaries to the osquery process or watcher.
5. An extension verifies the manager, marks its registry as external, and registers metadata and routes.
6. The manager validates the SDK, assigns a UUID, publishes routes, and returns option values.
7. The extension applies active config, logger, and distributed plugin selections, then starts its UUID-specific runner and watcher.
8. Core registry calls are routed to the extension; extension SQL requests are delegated to core.
9. Watchers monitor both endpoints and remove or terminate failed participants.
10. Graceful shutdown stops servers and removes stale endpoint paths.

## Core Component Inventory

| Source file | Core components | Responsibility |
| --- | --- | --- |
| `extensions.h` | `ExtensionInfo` | Extension metadata, public lifecycle functions, socket derivation, SQL bridge declaration. |
| `extensions.cpp` | `ExtensionManagerWatcher` | Manager-side extension health monitoring and route cleanup. |
| `impl_thrift.cpp` | `ExtensionManagerHandler` | Thrift manager endpoint implementation and type conversion. |
| `impl_thrift.cpp` | `ImplExtensionClient` | PIMPL storage for Thrift client transport and generated clients. |
| `impl_thrift.cpp` | `ImplExtensionRunner` | PIMPL storage for Thrift server transport, processor, and lifecycle state. |
| `interface.h` | `ImplExtensionClient`, `ImplExtensionRunner` | Forward declarations for transport-specific implementation state. |
| `interface.h` | `Option` | Current and default flag values exposed to extensions. |
| `interface.cpp` | `UuidGenerator` | Thread-safe transient route UUID allocation and release. |

## Source References

The implementation can be inspected in the repository sources:

- [`extensions.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/extensions/extensions.h)
- [`extensions.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/extensions/extensions.cpp)
- [`interface.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/extensions/interface.h)
- [`interface.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/extensions/interface.cpp)
- [`impl_thrift.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/extensions/impl_thrift.cpp)

## Design Constraints

- Extension names must be unique among active registrations.
- Route UUIDs are transient and must not be treated as durable identifiers.
- Registry broadcasts are the source of truth for whether a route remains active.
- Extensions must use the manager API for core SQL and option access.
- Autoloaded binaries must satisfy platform suffix and permission checks.
- Endpoint availability is asynchronous, so startup and required-extension checks use bounded retries.
- Transport details remain behind the runner and client PIMPL structures, allowing the native API to remain stable while the Thrift implementation changes.
