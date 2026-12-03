# Routes Arp

The Routes Arp module implements the Darwin networking tables that expose kernel route entries and IPv4 neighbor mappings to osquery. It reads route messages through the macOS system control interface, converts socket addresses into osquery values, associates route indexes with interface names, and emits rows for route and ARP-cache queries.

The implementation is contained in [`routes.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/darwin/routes.cpp). Its four documented core components are the address and interface helpers `ifaddrs`, `rt_msghdr`, `sockaddr`, and `sockaddr_dl`.

## Purpose And Scope

Routes Arp serves two related table operations:

- **Routes**: reports route entries for local, gateway, dynamic, modified, static, blackhole, router, and proxy route classes.
- **ARP cache**: reports IPv4 link-layer entries from the Darwin routing table, including the address, MAC address, permanence state, and interface when available.

The module is Darwin-specific. It relies on `getifaddrs`, `sysctl`, route message headers, Darwin socket-address structures, and link-layer address structures rather than a portable `/proc` or command-line data source.

## Architecture Overview

The module has a small transformation pipeline. Interface discovery produces an index-to-name map, route-class enumeration selects the kernel table to read, socket-address parsing builds an address map, and row generators produce either route or ARP fields.

```mermaid
flowchart LR
    Query["osquery table query"] --> Routes["genRoutes"]
    Query --> Arp["genArpCache"]
    Routes --> Interface["genInterfaceMap"]
    Arp --> Interface
    Routes --> RouteTypes["Route type list"]
    Arp --> ArpTypes["ARP type list"]
    RouteTypes --> Reader["genRouteTableType"]
    ArpTypes --> Reader
    Interface --> Reader
    Reader --> Sysctl["Darwin sysctl route messages"]
    Sysctl --> AddressMap["sockaddr address map"]
    AddressMap --> RouteRow["genRoute"]
    AddressMap --> ArpRow["genArp"]
    RouteRow --> Results["QueryData rows"]
    ArpRow --> Results
```

## Core Components

### Interface Address Discovery

`genInterfaceMap` uses `getifaddrs` to enumerate local interfaces. It keeps entries whose address family is `AF_LINK`, casts those addresses to `sockaddr_dl`, and maps each link-layer interface index to its interface name. The resulting `InterfaceMap` is used for both route and ARP rows.

If interface enumeration fails, the helper returns an empty map. Route collection can still continue, but rows whose kernel route index has no matching name receive the default value produced by the map lookup.

### Route Message Header

The `rt_msghdr` structure represents one Darwin kernel route message. `genRouteTableType` reads the message length from `rtm_msglen`, obtains the header's route flags, metrics, route index, expiration data, and address-presence bitmask, and then dispatches to the appropriate row generator.

The route generator exposes these fields:

| Field | Source or behavior |
| --- | --- |
| `flags` | `rtm_flags` from the route message |
| `mtu` | `rtm_rmx.rmx_mtu` |
| `hopcount` | `rtm_rmx.rmx_hopcount` |
| `destination` | Destination socket address, when present |
| `gateway` | Gateway socket address, when present |
| `netmask` | Prefix length derived from the netmask, with default-route and host defaults handled explicitly |
| `source` | Always an empty string because Darwin routes do not provide this field here |
| `metric` | Always `0` because this implementation does not expose a Darwin route metric |
| `type` | The selected route type, such as `gateway` or `static` |
| `interface` | Interface name resolved from the route index when a gateway address is present |

### Socket Address Map

The `sockaddr` component is represented by the `AddressMap` assembled after each route header. The `rtm_addrs` bitmask determines which `RTAX_*` address slots are present. Present addresses are appended in slot order, and each address advances by its `sa_len`; absent slots receive `nullptr`.

The map allows the row generators to access destination, gateway, and netmask addresses without assuming that every route message contains all address types. Address conversion is delegated to the shared networking utilities `ipAsString`, `netmaskFromIP`, and `macAsString`.

### Link-Layer Socket Address

The `sockaddr_dl` component provides two distinct pieces of information:

- During interface discovery, `sdl_index` identifies the interface and `sdl_name` supplies its name through the containing `ifaddrs` entry.
- During ARP processing, `sdl_alen` indicates whether a link-layer address is present, and `LLADDR` supplies the bytes converted into the `mac` field.

An ARP entry with no link-layer bytes is emitted with `mac` set to `incomplete`.

## Route Type Classification

The route table is queried once for each supported Darwin route flag. The module maps kernel flags to stable string values before generating rows.

| Darwin flag | Exposed type |
| --- | --- |
| `RTF_LOCAL` | `local` |
| `RTF_GATEWAY` | `gateway` |
| `RTF_DYNAMIC` | `dynamic` |
| `RTF_MODIFIED` | `modified` |
| `RTF_STATIC` | `static` |
| `RTF_BLACKHOLE` | `blackhole` |
| `RTF_ROUTER` | `router` |
| `RTF_PROXY` | `proxy` |

The ARP cache uses `RTF_LLINFO`, exposed internally as `linklayer`. Unlike route rows, link-layer rows are passed to `genArp` and do not receive a route `type` field.

## Route Query Flow

`genRoutes` creates an empty result set, builds the interface map, and evaluates the query's optional `type` constraint. Only route types that are absent from the constraint or match it are read. Each selected type is passed to `genRouteTableType`, which appends successfully decoded rows.

```mermaid
flowchart TD
    Start["Start route query"] --> Map["Build interface index map"]
    Map --> Filter["Check type constraint"]
    Filter -->|"Type selected"| Size["Ask sysctl for message buffer size"]
    Filter -->|"Type excluded"| Next["Evaluate next route type"]
    Size -->|"No buffer"| Next
    Size -->|"Buffer available"| Read["Read route messages with sysctl"]
    Read --> Parse["Walk messages using rtm_msglen"]
    Parse --> Addresses["Build RTAX address map"]
    Addresses --> Row["Generate route row"]
    Row --> Append["Append successful row"]
    Append --> Next
    Next --> Filter
```

### Address And Netmask Handling

For a route row, the destination and gateway are converted when the corresponding address bits are set. Netmask behavior is deliberately explicit:

1. IPv4 default destination `0.0.0.0` and IPv6 default destination `::` receive netmask `0`.
2. If a netmask address exists, its family is set to match the destination family and the address is converted to a prefix length.
3. If no netmask exists, IPv6 destinations default to `128` and IPv4 destinations default to `32`.

This ensures that default routes, ordinary network routes, and host routes have a deterministic `netmask` value even when the kernel message omits a mask.

## ARP Cache Flow

`genArpCache` builds the same interface map used by route collection, then reads the single `RTF_LLINFO` class. `genArp` accepts only entries whose destination family is `AF_INET`; non-IPv4 entries return a failure status and are omitted from the results.

```mermaid
sequenceDiagram
    participant Query as "ARP query"
    participant Cache as "genArpCache"
    participant Reader as "genRouteTableType"
    participant Kernel as "Darwin sysctl"
    participant Generator as "genArp"
    Query->>Cache: Request ARP rows
    Cache->>Cache: Build interface index map
    Cache->>Reader: Read linklayer entries
    Reader->>Kernel: Request RTF_LLINFO table
    Kernel-->>Reader: Return route messages
    Reader->>Reader: Build socket address map
    Reader->>Generator: Decode one entry
    Generator-->>Reader: Return row or reject non IPv4 entry
    Reader-->>Cache: Append successful rows
    Cache-->>Query: Return QueryData
```

The ARP row contains:

| Field | Behavior |
| --- | --- |
| `address` | IPv4 destination converted to text |
| `mac` | Link-layer address converted to text, or `incomplete` when unavailable |
| `permanent` | `1` when `rmx_expire` is zero, otherwise `0` |
| `interface` | Interface name resolved from `rtm_index` when the message includes a gateway address |

The implementation notes that published entries could also be detected, but it does not currently expose a separate published field.

## Kernel Buffer Processing

`genRouteTableType` performs a two-call `sysctl` pattern:

1. It constructs a management information base containing `CTL_NET`, `PF_ROUTE`, `AF_UNSPEC`, `NET_RT_FLAGS`, and the selected route flag.
2. It asks for the required byte count without a destination buffer.
3. It returns without rows when the call fails or the reported size is zero.
4. It allocates the buffer and performs the data read.
5. It walks the buffer until its end, advancing by each message's `rtm_msglen`.
6. It frees the buffer after processing.

This approach lets one implementation handle both route and ARP records while preserving the variable-length socket-address layout used by Darwin route messages.

## Component Interaction

```mermaid
classDiagram
    class genRoutes {
        +QueryData generate(QueryContext)
    }
    class genArpCache {
        +QueryData generate(QueryContext)
    }
    class genInterfaceMap {
        +InterfaceMap mapInterfaces()
    }
    class genRouteTableType {
        +void readType(RouteType, InterfaceMap, QueryData)
    }
    class genRoute {
        +Status decodeRoute(rt_msghdr, AddressMap, Row)
    }
    class genArp {
        +Status decodeArp(rt_msghdr, AddressMap, Row)
    }
    class ifaddrs {
        +interface name
        +link address
    }
    class rt_msghdr {
        +flags
        +message length
        +route metrics
        +address bitmask
    }
    class sockaddr {
        +family
        +length
        +address bytes
    }
    class sockaddr_dl {
        +interface index
        +link address length
    }
    genRoutes --> genInterfaceMap
    genRoutes --> genRouteTableType
    genArpCache --> genInterfaceMap
    genArpCache --> genRouteTableType
    genRouteTableType --> genRoute
    genRouteTableType --> genArp
    genInterfaceMap --> ifaddrs
    genInterfaceMap --> sockaddr_dl
    genRouteTableType --> rt_msghdr
    genRouteTableType --> sockaddr
    genArp --> sockaddr_dl
```

## Dependencies And Platform Boundary

The module's direct dependencies fall into three groups:

- **Darwin networking APIs**: `ifaddrs.h`, `net/if_dl.h`, `net/route.h`, `sys/sysctl.h`, and address-family definitions from `arpa/inet.h`.
- **osquery infrastructure**: core and table types, logger support, and shared POSIX networking conversion utilities.
- **C++ and Boost support**: standard containers and strings, formatting and allocation facilities, and Boost string trimming support included by the source.

The route and ARP data source is the Darwin kernel routing information base. The module does not invoke an external networking command, persist state, or maintain its own cache.

## Error And Omission Behavior

Rows are omitted rather than partially emitted in several cases:

- Interface discovery failure produces an empty interface map but does not itself abort route collection.
- A route-table size query or data read failure causes that route class to be skipped.
- A malformed or unsupported ARP family is rejected by `genArp`.
- A route message is emitted only when its selected generator returns a successful `Status`.

The implementation assumes the kernel-provided message layout is valid while walking variable-length addresses. It uses the message's own length and address lengths to advance through the buffer.

## Operational Summary

At runtime, Routes Arp is a read-only adapter between Darwin's routing socket data structures and osquery's row-oriented query model. Route queries can narrow work through the `type` constraint, while ARP queries read only link-layer entries and retain IPv4 records. Shared interface mapping and address conversion keep the two table paths consistent without duplicating kernel-buffer parsing.
