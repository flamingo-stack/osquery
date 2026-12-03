# Osquery Utils Pidfile

The Osquery Utils Pidfile module provides a small, platform-oriented abstraction for creating, locking, reading, writing, and removing process identifier files. It exposes a move-only `Pidfile` owner and a set of lower-level file-operation helpers. All fallible operations return `Expected`, allowing callers to distinguish operational failures without relying on exceptions.

The module is defined by [`pidfile.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/pidfile/pidfile.h). The supplied module tree identifies one internal component, `osquery::Pidfile::PrivateData`; the implementation details behind that opaque state are intentionally hidden from callers.

## Purpose And Scope

A pidfile normally provides two related capabilities:

- Establishing exclusive ownership of a path so that competing process instances can detect a busy instance.
- Persisting and later reading a process identifier represented as an unsigned 64-bit value.

The public interface separates the high-level lifecycle API from primitive file operations. This supports normal use through `create` and `read`, while also making individual file steps available to code that needs more explicit control.

The header does not specify the concrete locking primitive, file permissions, serialization format beyond the process identifier result type, or the exact cleanup policy after every failure. Those details belong to the implementation and should not be inferred from the public declaration alone.

## Architecture Overview

`Pidfile` uses a public façade with private implementation state. The façade owns a path-associated resource, while the static helpers operate on an explicit `FileHandle` and path.

```mermaid
flowchart TD
    Caller["Pidfile Consumer"] --> HighLevel["High-Level API"]
    HighLevel --> Create["Pidfile::create"]
    HighLevel --> Read["Pidfile::read"]
    Create --> PrivateData["PrivateData Resource State"]
    Create --> FileOps["File Operation Helpers"]
    Read --> FileOps
    FileOps --> CreateFile["createFile"]
    FileOps --> LockFile["lockFile"]
    FileOps --> ReadFile["readFile"]
    FileOps --> WriteFile["writeFile"]
    FileOps --> CloseFile["closeFile"]
    FileOps --> DestroyFile["destroyFile"]
    FileOps --> Filesystem["Operating System Filesystem"]
```

### Core Component

| Component | Responsibility |
| --- | --- |
| `osquery::Pidfile::PrivateData` | Opaque per-instance state held by `std::unique_ptr`; its fields and invariants are private to the implementation. |
| `osquery::Pidfile` | Move-only public owner for pidfile lifecycle operations and the associated error vocabulary. |
| `osquery::Pidfile::FileHandle` | Signed 64-bit handle value passed between the primitive file helpers. |

## Public API

### Creating A Managed Pidfile

`Pidfile::create(const std::string& path)` returns `Expected<Pidfile, Error>`. A successful result contains a managed `Pidfile` object. A failure contains one of the declared `Error` values.

The operation is marked `noexcept`, so callers should inspect the `Expected` result rather than expect an exception-based error path. The returned object is move-constructible and move-assignable, but copying is disabled. This makes ownership transfer explicit and prevents accidental duplication of the same managed resource.

### Reading A Process Identifier

`Pidfile::read(const std::string& path)` returns `Expected<std::uint64_t, Error>`. This is the read-only, high-level entry point for obtaining the process identifier stored at a path.

A successful read yields an unsigned 64-bit value. An unsuccessful read can report file, access, process-state, allocation, or validation errors through `Error`.

### Primitive File Operations

The following helpers expose the lower-level stages used to manage a pidfile:

| Function | Result | Role |
| --- | --- | --- |
| `createFile(path)` | `Expected<FileHandle, Error>` | Opens or creates the file and returns a handle on success. |
| `lockFile(file_handle)` | `Expected<FileHandle, Error>` | Applies the module's file-locking step and returns a handle result. |
| `readFile(file_handle)` | `Expected<std::string, Error>` | Reads the file content as a string. |
| `writeFile(file_handle)` | `boost::optional<Error>` | Writes the module's pidfile content; an empty optional represents success, while a present value identifies failure. |
| `closeFile(file_handle)` | `void` | Closes a handle without returning an error. |
| `destroyFile(file_handle, path)` | `void` | Performs final handle/path cleanup without returning an error. |

The declaration does not expose the content supplied to `writeFile`; callers should use the high-level API unless they have a reason to coordinate these primitives directly.

## Error Model

`Pidfile::Error` defines the failure categories available to callers:

| Error | Meaning In The Public Contract |
| --- | --- |
| `Unknown` | An unspecified failure that does not fit another category. |
| `Busy` | The pidfile or its lock is already owned or otherwise unavailable. |
| `NotRunning` | The referenced process is not running or the pidfile does not describe an active instance. |
| `AccessDenied` | The operation lacks permission for the file or path. |
| `MemoryAllocationFailure` | Required memory could not be allocated. |
| `IOError` | A filesystem or file-handle operation failed. |
| `InvalidProcessID` | The stored process identifier is malformed or invalid. |

The stream insertion overload, `operator<<(std::ostream&, const Pidfile::Error&)`, provides a textual representation for logging and diagnostics. The header does not define the exact rendered strings.

## Lifecycle And Ownership

The managed object follows RAII-style ownership: construction is obtained through `create`, destruction is handled by `~Pidfile`, and ownership can be transferred through move operations. Copy construction and copy assignment are deleted.

```mermaid
stateDiagram-v2
    [*] --> Unowned
    Unowned --> Creating: create(path)
    Creating --> Owned: Expected contains Pidfile
    Creating --> Failed: Expected contains Error
    Owned --> MovedFrom: move construction or assignment
    Owned --> Released: destructor
    MovedFrom --> Owned: destination owns state
    Released --> [*]
    Failed --> [*]
```

A moved-from object remains a valid C++ object, but callers should treat ownership as having transferred to the destination. The implementation defines the exact post-move state.

## Typical Process Flow

The high-level flow can be understood as an acquisition path followed by an observation path. The exact order of internal primitive calls is an implementation detail, but the public responsibilities are represented below.

```mermaid
sequenceDiagram
    participant Consumer as "Pidfile Consumer"
    participant API as "Pidfile API"
    participant FS as "Filesystem"
    Consumer->>API: create(path)
    API->>FS: Open or create pidfile
    FS-->>API: File handle or failure
    API->>FS: Acquire file lock
    FS-->>API: Lock result
    API-->>Consumer: Expected<Pidfile, Error>
    Consumer->>API: read(path)
    API->>FS: Read pidfile content
    FS-->>API: Text or failure
    API-->>Consumer: Expected<uint64_t, Error>
    Consumer->>API: Destroy managed Pidfile
    API->>FS: Close and clean up resource
```

## Recommended Integration Pattern

Callers should keep error handling adjacent to each fallible operation. A conceptual usage pattern is:

```cpp
const auto result = osquery::Pidfile::create(path);
if (!result) {
  // Inspect the Error value and choose a caller-specific response.
  return;
}

osquery::Pidfile pidfile = std::move(result.value());
```

When only the stored identifier is needed, use `Pidfile::read` and handle `InvalidProcessID`, `NotRunning`, `AccessDenied`, and `IOError` according to the caller's policy. The example deliberately does not assume a particular `Expected` accessor beyond the interface's stated result type; consult the repository's `expected` implementation for the exact consumption idioms.

## Resource And Failure Boundaries

The module has several explicit boundaries where failures can be surfaced:

```mermaid
flowchart LR
    Start["Requested Path"] --> Open["Create Or Open File"]
    Open -->|"failure"| OpenError["IOError, AccessDenied, or MemoryAllocationFailure"]
    Open --> Lock["Acquire Lock"]
    Lock -->|"failure"| LockError["Busy or IOError"]
    Lock --> Write["Persist Process Identifier"]
    Write -->|"failure"| WriteError["IOError or AccessDenied"]
    Write --> Active["Managed Pidfile"]
    Active --> Cleanup["Close And Destroy"]
    ReadPath["Read Path"] --> ReadContent["Read Text"]
    ReadContent --> Parse["Validate Process Identifier"]
    Parse -->|"invalid"| ParseError["InvalidProcessID"]
    Parse -->|"valid"| ProcessID["uint64_t Process Identifier"]
```

This diagram describes the error categories available at the API boundary, not a guaranteed one-to-one mapping of every platform error. The implementation may normalize multiple operating-system failures into one `Error` value.

## Platform And Dependency Considerations

The public header is C++ and depends on:

- `boost::optional` for the non-`Expected` result used by `writeFile`.
- The repository's `osquery/utils/expected/expected.h` abstraction for typed success-or-error results.
- The C++ filesystem, memory, integer, string, and stream facilities used by the declaration.

The module tree lists no direct dependency on another osquery module as a core component of this module. The pidfile implementation nevertheless relies on operating-system filesystem and process semantics, so behavior can vary by platform. In particular, lock behavior, path permissions, process existence checks, and cleanup semantics should be verified against the implementation and platform tests before being treated as portable guarantees.

## Testing And Diagnostics Guidance

Tests or callers exercising this module should cover at least the following boundaries:

1. Successful creation of a new pidfile.
2. A second creation attempt against an already-owned path, including the `Busy` result.
3. Reading valid process identifier content.
4. Invalid, empty, or otherwise malformed content producing `InvalidProcessID` where applicable.
5. Missing paths and paths that cannot be accessed.
6. Move construction, move assignment, and destruction of the managed object.
7. Cleanup after failures during opening, locking, writing, or closing.
8. Platform-specific behavior for permissions, stale files, and process liveness.

For diagnostics, stream `Pidfile::Error` through the provided insertion operator rather than depending on enum ordinal values. Error ordinals are not a stable user-facing representation.

## Design Constraints

- **Move-only ownership:** A `Pidfile` cannot be copied, preventing two objects from appearing to own one managed pidfile resource.
- **Opaque implementation:** `PrivateData` keeps platform-specific state and invariants out of the public interface.
- **Typed failures:** `Expected` makes normal operation and failure explicit at the call site.
- **Noexcept boundaries:** The declared fallible entry points are `noexcept`; callers must inspect their returned result.
- **Separate low-level helpers:** File-handle operations can be composed internally without exposing implementation state directly.
- **Non-throwing cleanup helpers:** Closing and destroying return no error, so cleanup reporting must be handled by implementation logging or surrounding policy if needed.

## Source Reference

- [Osquery Utils Pidfile Header](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/pidfile/pidfile.h)
