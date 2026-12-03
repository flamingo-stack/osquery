# Osquery Worker Ipc Posix

The Osquery Worker Ipc Posix module provides the POSIX pipe-channel factory used to establish table-oriented interprocess communication between an osquery parent process and a worker process. Its public surface is intentionally small: `GetChannelType` binds the factory to `PipeChannel`, while `PipeChannelTicket` safely transfers the file descriptors needed to construct parent and child channels.

The module is implemented in `osquery/worker/ipc/posix/pipe_channel_factory.h`. The implementation depends on the shared table-channel abstractions and the POSIX-specific `PipeChannel` type. The available component inventory contains one specialization, `GetChannelType<PipeChannelFactory>`, and the supporting ticket and factory declarations in the same header.

## Purpose and Scope

Osquery Worker Ipc Posix addresses channel setup rather than query execution or table serialization. It coordinates the operating-system resources required for a bidirectional pipe connection:

- Creates a ticket containing read and write pipe endpoints.
- Transfers individual descriptors to a parent or child channel exactly once.
- Associates a channel with a table name and, for the parent side, a child process identifier.
- Selects `PipeChannel` as the channel type for `PipeChannelFactory` through a template specialization.
- Closes any descriptors that remain owned by a ticket when the ticket is destroyed.

The module does not expose the pipe arrays directly, and it does not permit copying a ticket. These constraints make descriptor ownership explicit during process and channel construction.

## Architecture Overview

The module sits between the generic table-channel factory framework and the POSIX pipe implementation. The factory inherits from `TableChannelFactoryBase`, while `GetChannelType` supplies the concrete channel type expected by that framework.

```mermaid
flowchart LR
    FactoryBase["Table Channel Factory Base"] --> Factory["Pipe Channel Factory"]
    Factory --> Ticket["Pipe Channel Ticket"]
    Factory --> PipeChannel["Pipe Channel"]
    Ticket --> PipeChannel
    PipeChannel --> Parent["Parent Process"]
    PipeChannel --> Child["Worker Process"]
```

### Component Responsibilities

| Component | Responsibility |
| --- | --- |
| `GetChannelType<PipeChannelFactory>` | Maps the factory to its concrete `PipeChannel` type through the `Channel` alias. |
| `PipeChannelTicket` | Owns two read-pipe descriptors and two write-pipe descriptors until ownership is transferred or the ticket is destroyed. |
| `PipeChannelFactory` | Creates tickets, constructs parent and child channels, and resolves a table name from a child process identifier. |
| `PipeChannel` | Stores the table name, one read descriptor, one write descriptor, and the remote process identifier for a channel instance. |
| `TableChannelFactoryBase` | Provides the generic factory integration point used by the POSIX factory. Its implementation is outside the supplied component code. |
| `TableChannelBase` | Provides the common base for `PipeChannel`; its implementation is outside the supplied component code. |

## Factory Type Binding

The specialization below is the compile-time bridge between generic factory code and the POSIX implementation:

```cpp
class PipeChannelFactory;
template <>
struct GetChannelType<PipeChannelFactory> {
  using Channel = PipeChannel;
};
```

Generic code can therefore ask for the channel type associated with `PipeChannelFactory` without hard-coding the POSIX channel in the generic factory base. This keeps the factory protocol reusable across channel implementations while allowing the POSIX module to provide its own transport.

## Pipe Channel Ticket

`PipeChannelTicket` is a move-only resource holder. It contains two fixed-size arrays:

- `read_pipe_fds_`, containing two read-side descriptors.
- `write_pipe_fds_`, containing two write-side descriptors.

Each descriptor is initialized to `-1`, which represents an unavailable or already-released descriptor. The default constructor is private, so tickets are created by `PipeChannelFactory` through the friendship declaration. The array-based constructor initializes the ticket from the descriptor pairs produced by the factory implementation.

### Ownership Transfer

`getAndUseReadFd` and `getAndUseWriteFd` implement one-way descriptor transfer. If the ticket has not been consumed, each method uses `std::exchange` to return the selected descriptor and replace the stored value with `-1`. A subsequent request after the ticket has been marked used returns `-1`.

The header exposes the index parameter directly, so callers are responsible for selecting a valid index for the relevant pipe array. The ticket protects the descriptor lifetime and prevents repeated use of a consumed ticket, but the supplied code does not show additional index validation.

```mermaid
flowchart TD
    TicketCreated["Ticket Created"] --> DescriptorOwned["Ticket Owns Descriptors"]
    DescriptorOwned --> ReadTransfer["Transfer Read Descriptor"]
    DescriptorOwned --> WriteTransfer["Transfer Write Descriptor"]
    ReadTransfer --> DescriptorReleased["Stored Slot Becomes -1"]
    WriteTransfer --> DescriptorReleased
    DescriptorOwned --> TicketDestroyed["Ticket Destroyed"]
    TicketDestroyed --> CloseRemaining["Close Remaining Descriptors"]
```

### Destruction Behavior

The destructor checks every descriptor in both arrays. Any value greater than or equal to zero is closed. Transferred descriptors have already been replaced with `-1`, so the ticket no longer closes resources owned by a constructed channel. This provides exception-safe cleanup for descriptors that were created but not yet consumed.

### Move Semantics

Copy construction and copy assignment are deleted because duplicating a ticket would make descriptor ownership ambiguous. Move construction and move assignment transfer the descriptor arrays and the usage state, then invalidate the source ticket.

A move from a ticket whose `used_` flag is already true throws `std::logic_error`. A successful move invalidates the source by setting `used_` to true and filling both arrays with `-1`. The move assignment operator applies the same used-ticket check before replacing the destination state.

## Channel Construction

`PipeChannelFactory` exposes three operations for channel setup:

1. `createChannelTicket()` obtains the paired pipe resources needed to build the two ends of a channel.
2. `createChildChannel(table_name, channel_ticket)` consumes the ticket to create the child-side `PipeChannel`.
3. `createParentChannel(table_name, channel_ticket, child_pid)` consumes the ticket to create the parent-side `PipeChannel` and records the worker process identifier.

The private `createChannelImpl` method centralizes construction from a table name, read descriptor, write descriptor, and optional child process identifier. The default process identifier is `0`, which is suitable for a channel that does not need to associate itself with a child process.

The supplied `PipeChannel` constructor confirms the resulting channel state:

```cpp
PipeChannel::PipeChannel(const std::string& table_name,
                         int read_pipe_fd,
                         int write_pipe_fd,
                         pid_t remote_pid)
    : TableChannelBase<PipeChannel>(table_name),
      read_pipe_fd(read_pipe_fd),
      write_pipe_fd(write_pipe_fd),
      remote_pid(remote_pid) {}
```

The factory also declares `getTableNameFromPid(pid_t pid)`, which provides the reverse lookup used when a process identifier must be mapped to a table name. The supplied header does not define the lookup algorithm or its failure behavior, so callers should treat those details as implementation-specific.

## Parent and Worker Interaction

The ticket contains four descriptors because a full-duplex connection requires separate read and write pipes. The factory consumes the appropriate endpoints when constructing each process-side channel. The resulting channels retain one read descriptor, one write descriptor, and the identity of the remote process.

```mermaid
sequenceDiagram
    participant Factory as Pipe Channel Factory
    participant Ticket as Pipe Channel Ticket
    participant Parent as Parent Process
    participant Worker as Worker Process

    Factory->>Ticket: Create paired pipe descriptors
    Factory->>Parent: Create parent channel from ticket
    Ticket-->>Parent: Transfer selected read and write descriptors
    Factory->>Worker: Create child channel from ticket
    Ticket-->>Worker: Transfer selected read and write descriptors
    Parent->>Worker: Exchange table-channel messages through pipes
    Worker-->>Parent: Return responses through pipes
    Ticket->>Ticket: Close any descriptors not transferred
```

The sequence describes the ownership protocol represented by the declarations. The precise message format and I/O operations belong to `PipeChannel` and the shared table-channel code, which were not included in the supplied core component body.

## Process Flow

The expected setup flow is:

```mermaid
flowchart TD
    Start["Start Channel Setup"] --> CreateTicket["Create Channel Ticket"]
    CreateTicket --> SelectParent["Select Parent Endpoints"]
    SelectParent --> CreateParent["Create Parent Channel"]
    CreateParent --> SelectChild["Select Worker Endpoints"]
    SelectChild --> CreateChild["Create Child Channel"]
    CreateChild --> Active["Channels Own Transferred Descriptors"]
    Active --> Shutdown["Ticket Destruction Cleans Unused Descriptors"]
```

A ticket should remain available until the factory has constructed the required channel side. Once all needed descriptors have been extracted, the ticket is no longer a source of ownership for those descriptors. Moving a ticket after consumption is rejected, preventing a used resource holder from being silently reused.

## Error and Safety Characteristics

The module encodes several safety properties directly in its types and lifecycle rules:

- **No accidental copying:** deleted copy operations prevent multiple owners from referring to the same descriptor set.
- **Single-use transfer:** the `used_` state prevents reuse of a consumed ticket.
- **Moved-from invalidation:** moved-from tickets contain only invalid descriptor values and cannot close transferred resources.
- **Destructor cleanup:** descriptors left in a ticket are closed automatically.
- **Explicit failure for invalid moves:** moving from a used ticket throws `std::logic_error` rather than producing an ambiguous ownership state.
- **Factory-controlled creation:** private ticket construction ensures descriptor arrays originate from the factory protocol.

The header does not document behavior for invalid descriptor indexes, failed system calls, interrupted I/O, or channel-construction failures. Those cases must be evaluated in the corresponding implementation and shared IPC abstractions.

## Platform Context

Although the module is named POSIX, the supplied code is platform-oriented rather than platform-neutral: it uses `close`, `pid_t`, and pipe file descriptors. The factory therefore supplies the operating-system-specific channel binding while generic table-channel code remains reusable.

The module tree identifies `osquery-worker-ipc-posix` as a standalone module with `GetChannelType` as its indexed core component. No published upstream or downstream artifact relationship is recorded for this module in the available ecosystem facts. The broader osquery worker IPC system is represented here only through the included factory, ticket, and channel declarations.

## Maintenance Guidance

When modifying this module, preserve the following invariants:

1. Every descriptor stored in a ticket is either valid and owned by that ticket or set to `-1` after transfer.
2. A ticket must not become copyable unless descriptor duplication and ownership semantics are redesigned explicitly.
3. Moving a used ticket must remain a detectable error or be given an equally strict replacement policy.
4. Channel construction must consume only the endpoints intended for that process side.
5. Any change to the channel type binding must remain compatible with `TableChannelFactoryBase`.
6. Changes to process identity or table-name lookup should be reviewed together with the parent and worker lifecycle code.

## Known Boundaries of This Documentation

This documentation is based on the supplied `pipe_channel_factory.h` declarations, the available `PipeChannel` constructor definition, and the component inventory. The bodies of `createChannelTicket`, `createChildChannel`, `createParentChannel`, `createChannelImpl`, and `getTableNameFromPid` were not supplied. Consequently, this document describes their declared responsibilities and ownership contract without asserting unverified implementation details such as pipe creation flags, descriptor ordering, synchronization, serialization format, or error codes.
