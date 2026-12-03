# OpenBSM Process and Login Events

The Openbsm Process And Login Events module adapts macOS OpenBSM audit records into osquery event rows. It contains subscribers for process execution and lifecycle events and for OpenSSH login records. The implementation is a Darwin-specific event-table integration: OpenBSM supplies audit records, the event publisher supplies decoded event contexts, and the subscribers normalize selected audit tokens before adding rows to the osquery event stream.

This module is a child of [Osquery Tables Events Darwin](osquery-tables-events-darwin.md). Its sibling OpenBSM Socket Events handles audited networking activity, while this module focuses on process ancestry, execution metadata, and SSH login messages.

## Purpose And Scope

Openbsm Process And Login Events is responsible for:

- Registering process and SSH-login subscribers with the `event_subscriber` registry.
- Subscribing to OpenBSM execution, process-creation, process-exit, and OpenSSH audit events.
- Translating OpenBSM header, subject, return, argument, path, attribute, environment, and text tokens into osquery row columns.
- Maintaining a best-effort child-to-parent PID map across fork events.
- Adding event timestamps and host uptime to emitted rows.
- Converting IPv4 and IPv6 audit subject addresses into printable strings.

It does not implement the OpenBSM audit facility, the Darwin event publisher, audit-record tokenization, or the event-stream storage mechanism. Those responsibilities belong to the surrounding osquery event framework and macOS OpenBSM services.

## Architecture Overview

```mermaid
flowchart LR
    Audit["macOS OpenBSM Audit"] --> Publisher["OpenBSM Event Publisher"]
    Publisher --> Process["OpenBSM Process Subscriber"]
    Publisher --> Login["OpenBSM SSH Login Subscriber"]
    Process --> ProcessRows["Process Event Rows"]
    Login --> LoginRows["Login Event Rows"]
    Process --> PidMap["Child To Parent PID Map"]
    PidMap --> Process
    ProcessRows --> Stream["osquery Event Stream"]
    LoginRows --> Stream
```

The publisher supplies an `OpenBSMEventContextRef` containing decoded tokens and an `OpenBSMSubscriptionContextRef` identifying the subscribed audit event. Each subscriber inspects the context, builds a `Row`, calls `add`, and returns a status.

## Registered Subscribers

| Subscriber | Registry category | Registry name | Publisher | Responsibility |
| --- | --- | --- | --- | --- |
| `OpenBSMProcEvSubscriber` | `event_subscriber` | `process_events` | `OpenBSMEventPublisher` | Process execution, process creation, and process exit records |
| `OpenBSMSSHLoginSubscriber` | `event_subscriber` | `user_events` | `OpenBSMEventPublisher` | OpenSSH login audit records |

Both `init()` methods return `Status(0)`. Subscription setup occurs in `configure()`, which creates subscription contexts and registers each callback.

## Process Event Subscriber

### Subscribed Audit Events

`OpenBSMProcEvSubscriber::configure()` subscribes to these OpenBSM event identifiers:

| Audit identifier | Processing path | Meaning |
| --- | --- | --- |
| `AUE_EXECVE` | `handleExec` | Process execution |
| `AUE_POSIX_SPAWN` | `handleExec` | POSIX process spawn |
| `AUE_FORK` | `handleFork` | Process fork |
| `AUE_VFORK` | `handleFork` | Virtual-memory fork |
| `AUE_FORK1` | `handleFork` | Darwin fork variant |
| `AUE_DARWIN_RFORK` | `handleFork` | Darwin `rfork` variant |
| `AUE_RFORK` | `handleFork` | `rfork` |
| `AUE_EXIT` | `handleExit` | Process exit |

The callback dispatches by subscription event ID. Execution and spawn events create rows, fork events update the PID map, and exit events remove entries from it. An unknown event ID returns an error status rather than silently producing a row.

### Execution Row Construction

`handleExec` scans all tokens in the audit context and maps recognized token types as follows:

| Row column | Token source | Description |
| --- | --- | --- |
| `time` | `AUT_HEADER32`, `AUT_HEADER32_EX`, `AUT_HEADER64`, or `AUT_HEADER64_EX` | Audit timestamp in seconds |
| `auid` | Subject token | Audit user ID |
| `pid` | Subject token | Executing process ID |
| `uid` | Subject token | Real user ID |
| `gid` | Subject token | Real group ID |
| `euid` | Subject token | Effective user ID |
| `egid` | Subject token | Effective group ID |
| `address` | `AUT_SUBJECT32_EX` | IPv4 or IPv6 audit subject address |
| `status` | `AUT_RETURN32` or `AUT_RETURN64` | Execution return status or error value |
| `cmdline` | `AUT_EXEC_ARGS` | Space-separated execution arguments |
| `cmdline_size` | `AUT_EXEC_ARGS` | Length of the assembled command line |
| `path` | `AUT_PATH` | Executed path |
| `mode` | `AUT_ATTR32` | File mode formatted as an octal string |
| `owner_uid` | `AUT_ATTR32` | Executable owner user ID |
| `owner_gid` | `AUT_ATTR32` | Executable owner group ID |
| `fsid` | `AUT_ATTR32` | File-system identifier |
| `nid` | `AUT_ATTR32` | File node identifier |
| `dev` | `AUT_ATTR32` | Device identifier |
| `env` | `AUT_EXEC_ENV` | Space-separated execution environment values |
| `env_count` | `AUT_EXEC_ENV` | Number of environment entries reported by the token |
| `env_size` | `AUT_EXEC_ENV` | Length of the assembled environment string |
| `uptime` | `getUptime()` | Host uptime captured while processing the event |
| `parent` | Internal PID map | Best-effort parent PID, or `-1` when unavailable |

Argument and environment values are appended with a trailing space. The implementation does not perform shell quoting or escaping, so consumers should treat these fields as reconstructed audit text rather than a lossless command-line or environment serialization.

### Identity And Address Decoding

The helper `OpenBSM_AUT_SUBJECT32_EX` handles extended subject tokens. It writes audit and process identity fields and decodes the terminal address according to the token's address type:

```mermaid
flowchart TD
    Subject["Extended Subject Token"] --> Identity["Copy AUID, UID, GID, PID, EUID, And EGID"]
    Identity --> AddressType{"Address Type"}
    AddressType -->|"AU_IPv4"| IPv4["Decode With inet_ntop AF_INET"]
    AddressType -->|"Other"| IPv6["Copy IPv6 Bytes And Decode With inet_ntop AF_INET6"]
    IPv4 --> Row["Add Address To Row"]
    IPv6 --> Row
```

The helper returns without modifying the row when the token is not `AUT_SUBJECT32_EX`. The source uses `in_addr` and `in6_addr` values from the platform networking headers for conversion.

### Process Ancestry Tracking

OpenBSM fork records do not directly become output rows. Instead, `handleFork` extracts the parent PID from a subject token and the child PID from the first `AUT_ARG32` or `AUT_ARG64` argument. A nonzero return status indicates fork failure and stops processing without adding a mapping.

Successful pairs are stored as `ppid_map[child_pid] = parent_pid`. When a later execution record arrives, `handleExec` looks up the executing PID and writes the parent value. If the fork event was not observed, the row receives `parent = -1`.

When an exit record arrives, `handleExit` extracts the PID from the first recognized subject token and erases it from the map. This prevents mappings for terminated processes from accumulating indefinitely.

```mermaid
sequenceDiagram
    participant Audit as OpenBSM Audit
    participant Subscriber as Process Subscriber
    participant Map as PID Map
    participant Stream as Event Stream
    Audit->>Subscriber: Successful fork record
    Subscriber->>Map: Store child PID and parent PID
    Audit->>Subscriber: Execution record for child
    Subscriber->>Map: Look up parent PID
    Subscriber->>Stream: Add execution row with parent
    Audit->>Subscriber: Exit record
    Subscriber->>Map: Erase exiting PID
```

The mapping is explicitly best-effort. Events can be missed, arrive without the expected tokens, or be processed after a process has already generated an execution record. Malformed fork and exit records return an error status; a missing ancestry mapping is not treated as fatal.

### Process Callback Flow

```mermaid
flowchart TD
    Event["OpenBSM Process Event"] --> Dispatch["Dispatch By Audit Event ID"]
    Dispatch --> Exec{"Exec Or Spawn?"}
    Dispatch --> Fork{"Fork Variant?"}
    Dispatch --> Exit{"Exit?"}
    Exec --> Decode["Decode Tokens And Build Row"]
    Decode --> Parent["Attach Parent PID Or -1"]
    Parent --> Add["Add Process Row"]
    Fork --> Capture["Capture Parent And Child PIDs"]
    Capture --> Success{"Fork Succeeded?"}
    Success -->|"Yes"| Store["Store PID Mapping"]
    Success -->|"No"| Ignore["Ignore Failed Fork"]
    Exit --> Remove["Remove PID Mapping"]
```

## SSH Login Subscriber

`OpenBSMSSHLoginSubscriber::configure()` subscribes to audit event ID `32800`, the event identifier used by this implementation for OpenSSH login records. The callback creates one row for each matching event.

| Row column | Token source | Description |
| --- | --- | --- |
| `time` | OpenBSM header token | Audit timestamp in seconds |
| `auid` | `AUT_SUBJECT32` or `AUT_SUBJECT32_EX` | Audit user ID |
| `pid` | `AUT_SUBJECT32_EX` | Subject process ID when an extended subject is present |
| `uid` | `AUT_SUBJECT32_EX` | Real user ID when an extended subject is present |
| `gid` | `AUT_SUBJECT32_EX` | Real group ID when an extended subject is present |
| `euid` | `AUT_SUBJECT32_EX` | Effective user ID when an extended subject is present |
| `egid` | `AUT_SUBJECT32_EX` | Effective group ID when an extended subject is present |
| `address` | `AUT_SUBJECT32_EX` | IPv4 or IPv6 address when present |
| `message` | `AUT_TEXT` | Text prefixed with `OpenSSH: ` |
| `uptime` | `getUptime()` | Host uptime captured during callback processing |

The login callback does not parse the OpenSSH text into separate username, source, or authentication-method columns. It preserves the audit text as a single prefixed message.

```mermaid
flowchart LR
    LoginEvent["OpenSSH Audit Event"] --> Tokens["Header, Subject, And Text Tokens"]
    Tokens --> LoginRow["Build Login Row"]
    LoginRow --> Message["Prefix Text With OpenSSH"]
    Message --> AddLogin["Add Login Row"]
```

## Lifecycle And Error Handling

The subscribers use the common event-subscriber lifecycle:

1. Registry discovery constructs the registered subscriber.
2. `init()` returns success without installing subscriptions.
3. `configure()` creates a subscription context for each audit event ID.
4. The OpenBSM publisher invokes the callback.
5. The callback maps tokens and calls `add` for output-producing events.
6. The callback returns a success or error `Status`.

The process subscriber returns an error for an unexpected subscription event ID, malformed fork records without both PIDs, and malformed exit records without a recognized subject token. Failed forks are ignored successfully because no child process was created. The execution and login paths generally tolerate absent optional tokens and emit rows with only the fields that were present.

## Dependencies And Integration Points

The implementation includes or uses these integration points:

- `osquery/events/darwin/openbsm.h` supplies the OpenBSM publisher and event-context types.
- `osquery/registry/registry_factory.h` supplies the `REGISTER` mechanism.
- `osquery/utils/system/uptime.h` supplies `getUptime()`.
- `osquery/logger/logger.h` is included by the source, although the shown callbacks do not emit a log message.
- macOS `bsm/audit_kevents.h` supplies audit event identifiers and token IDs.
- macOS `bsm/libbsm.h` supplies the `tokenstr_t` token representation.
- `arpa/inet.h` supplies IPv4 and IPv6 presentation-format conversion.
- Standard C++ containers and strings supply the PID map and row text assembly.

The module consumes no separately recorded package artifact in the supplied ecosystem facts. Its runtime behavior is assembled into the Darwin event-table portion of osquery.

## Operational Considerations And Limitations

- **Darwin-only implementation:** OpenBSM, `libbsm`, audit event identifiers, and the included networking headers are macOS-specific.
- **Best-effort ancestry:** The `parent` column is only as complete as the observed fork stream. Missing mappings are represented as `-1`.
- **Token-dependent fields:** Rows can omit fields when the corresponding audit token is not present or uses an unsupported token shape.
- **Text reconstruction:** Command-line and environment values are concatenated with spaces and are not shell-escaped.
- **Potential subject-token discrepancy:** In the shown `AUT_SUBJECT64` execution branch, the PID assigned to the local `pid` variable is read from the 32-bit subject member even though the row fields are populated from the 64-bit member. This is an implementation detail to verify when changing 64-bit audit handling.
- **Environment sensitivity:** Execution environment content may contain sensitive values. Consumers should apply appropriate access control and retention policies.
- **Login event granularity:** SSH login details remain in the `message` field rather than a normalized authentication schema.
- **No explicit filtering:** Once subscribed, the callbacks do not apply user-configurable process, path, or user filters in this source file.

## Extension Guidance

When extending Openbsm Process And Login Events:

1. Preserve the registry names `process_events` and `user_events` unless a compatibility migration is intentional.
2. Add subscriptions through `configure()` and keep callback dispatch aligned with the event ID.
3. Document every new row field with its source token and conversion semantics.
4. Treat 32-bit and 64-bit token variants separately and test each supported audit format.
5. Keep PID-map updates bounded to successful fork events and remove entries on exit.
6. Avoid assuming that token order is fixed unless the OpenBSM contract guarantees it.
7. Review privacy implications before exposing command-line arguments, environment values, addresses, or login text.
8. Test missed, malformed, and out-of-order audit records because ancestry tracking is intentionally best-effort.

## Source File

- [OpenBSM Process And Login Event Subscribers](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/events/darwin/openbsm_events.cpp)
