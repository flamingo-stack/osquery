# OpenBSM Socket Events

The Openbsm Socket Events module is a Darwin-only osquery event subscriber. It converts OpenBSM audit records for `connect`, `bind`, and `accept` operations into normalized osquery event rows containing process, socket, address, result, and timing data.

The implementation is in [`osquery/tables/events/darwin/socket_events.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/events/darwin/socket_events.cpp). It belongs to the Darwin event-table family documented in [osquery-tables-events-darwin](osquery-tables-events-darwin.md). Related process and login audit handling is documented in [Openbsm Process and Login Events](openbsm_process_and_login_events.md).

## Scope and Responsibilities

The module:

1. Registers `OpenBSMNetEvSubscriber` as the `socket_events` event subscriber.
2. Disables itself when socket auditing is not allowed or auditing is globally disabled.
3. Subscribes to `AUE_CONNECT`, `AUE_BIND`, and `AUE_ACCEPT`.
4. Decodes OpenBSM tokens into an osquery `Row`.
5. Publishes a row only when the audit record contains a remote address.

It does not implement an independent monitoring daemon. It consumes events from the existing `OpenBSMEventPublisher` and uses Darwin BSM, networking, and process APIs to decode each event.

## Architecture Overview

```mermaid
flowchart LR
    Audit["Darwin OpenBSM Audit"] --> Publisher["OpenBSM Event Publisher"]
    Publisher --> Subscriber["OpenBSM Network Subscriber"]
    Subscriber --> Decoder["Token Decoder"]
    Decoder --> Row["Normalized Event Row"]
    Row --> Store["osquery Event Storage"]
    Flags["Audit Configuration Flags"] --> Subscriber
```

The publisher supplies an event context containing OpenBSM tokens. The subscriber examines those tokens, builds a row, and calls `add` only after the row has a `remote_address` field.

## Subscriber Lifecycle

### Initialization

`OpenBSMNetEvSubscriber::init` returns failure with `Subscriber disabled via configuration` when either condition is true:

- `FLAGS_audit_allow_sockets` is false.
- `FLAGS_disable_audit` is true.

Otherwise, initialization succeeds. This check prevents subscriptions from being created when socket auditing is not permitted by configuration.

### Configuration

`configure` creates one subscription context for each of the following audit event identifiers:

| OpenBSM Identifier | Row Action | Meaning |
| --- | --- | --- |
| `AUE_CONNECT` | `connect` | A process attempts to connect to a network endpoint. |
| `AUE_BIND` | `bind` | A process binds a socket to a local address and port. |
| `AUE_ACCEPT` | `accept` | A process accepts an incoming connection. |

Each context stores its event identifier and is registered with `OpenBSMNetEvSubscriber::Callback`.

```mermaid
flowchart TD
    Start["Subscriber Initialization"] --> Enabled{"Socket Audit Enabled?"}
    Enabled -->|"No"| Disabled["Return Failure"]
    Enabled -->|"Yes"| Subscribe["Subscribe to Connect, Bind, and Accept"]
    Subscribe --> Wait["Wait for OpenBSM Events"]
    Wait --> Callback["Decode Callback"]
```

## Event Decoding

The callback iterates through the token list while ignoring `AUT_SOCKUNIX` tokens. The remaining token types contribute fields to a single row.

### Header Tokens

The `AUT_HEADER32`, `AUT_HEADER32_EX`, `AUT_HEADER64`, and `AUT_HEADER64_EX` cases provide the audit timestamp and determine the action. The timestamp is stored in the `time` column as a bigint. Recognized event types become `connect`, `bind`, or `accept`; unrecognized types are skipped.

### File Descriptor Tokens

`AUT_ARG32` and `AUT_ARG64` convert the argument value to a hexadecimal string and store it in `fd`. The value is represented as text rather than as a decimal integer.

### Subject Tokens

The `AUT_SUBJECT32`, `AUT_SUBJECT64`, and `AUT_SUBJECT32_EX` cases populate:

- `auid`: the audit user identifier.
- `pid`: the process identifier.

The process identifier is also retained locally so the callback can resolve the executable path after token processing.

### Return Tokens

`AUT_RETURN32` and `AUT_RETURN64` use `au_bsm_to_errno` to translate the audit return status. A successfully translated zero error produces `success = 1`; any nonzero error or conversion failure produces `success = 0`.

### Socket Address Tokens

`AUT_SOCKINET32` and `AUT_SOCKINET128` are decoded according to the current action:

- `bind` populates `local_address` and `local_port`.
- `connect` populates `remote_address` and `remote_port`.
- `accept` populates `remote_address`, but deliberately does not populate a remote port because the port value in the audit record is not considered reliable for this event.

The address helper supports both IPv4 and IPv6. It uses `inet_ntop` to produce a printable address, and the port is converted from network byte order with `ntohs`.

The socket family is normalized as follows:

| Darwin BSM Family | Row Value | Interpretation |
| --- | --- | --- |
| `2` | `2` | IPv4 / `AF_INET`. |
| `26` | `10` | IPv6 / `AF_INET6` on Darwin. |
| Other | `0` | Unknown or unsupported family. |

```mermaid
flowchart TD
    Tokens["OpenBSM Token List"] --> Header["Read Header and Action"]
    Header --> Subject["Read Audit User and PID"]
    Subject --> Socket["Read Socket Address"]
    Socket --> Action{"Action"}
    Action -->|"bind"| Local["Set Local Address and Port"]
    Action -->|"connect"| Remote["Set Remote Address and Port"]
    Action -->|"accept"| Accepted["Set Remote Address Only"]
    Local --> Result["Read Return Status"]
    Remote --> Result
    Accepted --> Result
    Result --> Complete["Complete Row"]
```

## Row Publication

After token decoding, the callback checks for `remote_address`. If it is present, the row receives two additional fields:

- `uptime`: the current system uptime from the osquery uptime utility.
- `path`: the executable path resolved from the event PID using `proc_pidpath`.

The completed row is then passed to `add`. If no remote address was decoded, no row is published and the callback still returns success.

This filtering means that a `bind` record is emitted only when the audit record also contains a remote address token. Although the decoder can populate local address fields for bind events, the final publication gate requires `remote_address` for every emitted row.

## Event Row Fields

The following fields can be produced by the implementation:

| Field | Source | Availability |
| --- | --- | --- |
| `time` | OpenBSM header timestamp | Recognized audit header. |
| `action` | OpenBSM event type | `connect`, `bind`, or `accept`. |
| `fd` | `AUT_ARG32` or `AUT_ARG64` | When an argument token is present; hexadecimal text. |
| `auid` | Subject token | When a supported subject token is present. |
| `pid` | Subject token | When a supported subject token is present. |
| `success` | Return token | When a supported return token is present. |
| `local_address` | Socket token | Primarily for `bind`. |
| `local_port` | Socket token | Primarily for `bind`. |
| `remote_address` | Socket token | Required for publication. |
| `remote_port` | Socket token | For `connect`; intentionally omitted for `accept`. |
| `family` | Socket address family | `2`, `10`, or `0`. |
| `uptime` | osquery uptime utility | Added before publication. |
| `path` | `proc_pidpath` | Added before publication; empty if path lookup fails. |

Fields are accumulated as tokens are encountered. Consequently, malformed, incomplete, or differently ordered audit records may produce rows with only the fields available in their token sequence.

## Dependencies and Integration

### OpenBSM and Darwin APIs

The module depends on:

- `bsm/audit_kevents.h` for event identifiers such as `AUE_CONNECT`.
- `bsm/libbsm.h` for token structures and `au_bsm_to_errno`.
- `arpa/inet.h` for address conversion and byte-order helpers.
- `libproc.h` for `proc_pidpath` and executable-path resolution.

### osquery Framework Services

The subscriber integrates with these osquery facilities:

- Event subscriber and registry APIs for lifecycle management and registration.
- Core flags for audit configuration.
- The OpenBSM event publisher for incoming audit contexts.
- The uptime utility for host-relative event timing.
- Event-row storage through the inherited `add` operation.

The module is not listed as consuming a separately versioned upstream artifact in the repository ecosystem metadata. Its behavior is assembled from the Darwin system APIs and osquery framework components above.

## Operational Considerations

- The feature is specific to macOS and requires OpenBSM audit events to be available.
- Both the socket-specific allow flag and the global audit-disable flag affect activation.
- Unix-domain socket records are excluded by the explicit `AUT_SOCKUNIX` check.
- Address conversion returns the string produced by `inet_ntop`; an address lookup failure can therefore leave an empty address string.
- `proc_pidpath` failure does not fail the event. The row is still eligible for publication, with an empty `path` value.
- Callback processing returns success after handling the token list, including when the row is filtered out.

## Component Reference

### `OpenBSMNetEvSubscriber`

The subscriber class owns initialization, subscription configuration, and callback processing. It is registered as:

```text
REGISTER(OpenBSMNetEvSubscriber, "event_subscriber", "socket_events")
```

### `getIpFromToken`

This helper reads the Darwin socket token, selects IPv4 or IPv6 decoding based on the BSM family, and returns a presentation-format address.

### `getPathFromPid`

This helper calls `proc_pidpath` with a process identifier and returns the executable path when the lookup succeeds, or an empty string otherwise.

## Summary

Openbsm Socket Events is a focused adapter between Darwin OpenBSM audit data and osquery event rows. Its most important design choices are configuration-gated activation, subscriptions limited to three network actions, token-by-token normalization, explicit exclusion of Unix sockets, and publication only for records with a remote address. These choices allow the broader Darwin event subsystem to expose useful network activity without introducing a separate event collection service.
