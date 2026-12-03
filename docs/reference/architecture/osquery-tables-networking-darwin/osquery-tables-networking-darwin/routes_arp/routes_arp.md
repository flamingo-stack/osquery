# Routes and ARP

The Routes and ARP sub-module adapts Darwin kernel route messages into osquery rows. It builds an interface-index map with `getifaddrs`, reads route tables through `PF_ROUTE` `sysctl` requests, walks variable-length `rt_msghdr` records, and converts socket addresses with shared POSIX networking helpers.

## Core Components

The implementation is in `osquery/tables/networking/darwin/routes.cpp` and uses these core structures:

- `osquery.osquery.tables.networking.darwin.routes::ifaddrs` supplies interface and link-layer records for interface-name resolution.
- `osquery.osquery.tables.networking.darwin.routes::rt_msghdr` describes each variable-length kernel route message.
- `osquery.osquery.tables.networking.darwin.routes::sockaddr` represents destination, gateway, and netmask addresses.
- `osquery.osquery.tables.networking.darwin.routes::sockaddr_dl` provides interface indexes and MAC-address bytes.

The main generators are `genRoutes`, `genArpCache`, and the shared `genRouteTableType` reader. `genRoute` decodes ordinary route rows; `genArp` decodes IPv4 link-layer entries.

## Architecture

```mermaid
flowchart LR
    Query["Networking table query"] --> Routes["genRoutes"]
    Query --> Arp["genArpCache"]
    Routes --> Reader["Read route class"]
    Arp --> Reader
    Reader --> Kernel["Darwin route sysctl"]
    Kernel --> Header["rt_msghdr"]
    Header --> Addresses["sockaddr address map"]
    Addresses --> RouteRow["Route row"]
    Addresses --> ArpRow["ARP row"]
    RouteRow --> Results["QueryData"]
    ArpRow --> Results
```

## Route Rows

The route generator reads these Darwin route classes and exposes the corresponding `type` values:

| Darwin flag | Table value |
| --- | --- |
| `RTF_LOCAL` | `local` |
| `RTF_GATEWAY` | `gateway` |
| `RTF_DYNAMIC` | `dynamic` |
| `RTF_MODIFIED` | `modified` |
| `RTF_STATIC` | `static` |
| `RTF_BLACKHOLE` | `blackhole` |
| `RTF_ROUTER` | `router` |
| `RTF_PROXY` | `proxy` |

The `type` query constraint is checked before each route class is read, allowing unrelated classes to be skipped. Route rows contain flags, MTU, hop count, destination, gateway, netmask, type, and an interface name when it can be resolved. Darwin-specific limitations are represented by `source` as an empty string and `metric` as `0`.

Netmask handling is deterministic: default IPv4 and IPv6 destinations receive `0`; an available mask is converted to a prefix length; and missing masks default to `32` for IPv4 or `128` for IPv6.

## ARP Rows

`genArpCache` reads `RTF_LLINFO` entries. `genArp` accepts only IPv4 destinations, then emits the address, MAC address, and permanence state. A missing link-layer address is represented as `incomplete`; `rmx_expire == 0` produces `permanent = 1`, otherwise the value is `0`. Non-IPv4 entries are rejected.

## Kernel Buffer Processing

`genRouteTableType` uses a two-stage `sysctl` call: first it obtains the required buffer size, then it reads the route messages into allocated memory. Each message advances by `rtm_msglen`. Within a message, the `rtm_addrs` bitmask determines which `RTAX_*` slots exist, and each present socket address advances by its `sa_len`.

```mermaid
sequenceDiagram
    participant Query as "Query"
    participant Reader as "Route reader"
    participant Kernel as "Darwin kernel"
    participant Decoder as "Row decoder"
    Query->>Reader: Request route or ARP rows
    Reader->>Kernel: Request buffer size
    Kernel-->>Reader: Required byte count
    Reader->>Kernel: Read route message buffer
    Kernel-->>Reader: Variable-length messages
    Reader->>Decoder: Pass header and address map
    Decoder-->>Reader: Row or rejected entry
    Reader-->>Query: Return QueryData
```

## Error and Resource Behavior

Interface enumeration failure yields an empty interface map but does not abort route reading. A failed size or data `sysctl` skips that route class. Rows are appended only when decoding returns a successful `Status`. The allocated kernel buffer is freed after processing, and no route or ARP state is persisted by the module.

For implementation details, see the verified source file at [routes.cpp](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/darwin/routes.cpp).
