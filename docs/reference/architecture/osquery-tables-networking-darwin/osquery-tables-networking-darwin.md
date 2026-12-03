# Osquery Tables Networking Darwin

The Osquery Tables Networking Darwin module provides macOS-specific table generators for inspecting IPv6 interface configuration, routing entries, and the ARP cache. It bridges osquery's SQL table model with Darwin networking APIs, including interface enumeration, `sysctl`, `ioctl`, `getifaddrs`, and the route message kernel interface.

The module is composed of two focused areas:

- [Interface IPv6](osquery-tables-networking-darwin/interface_ipv6/interface_ipv6.md) reads per-interface IPv6 hop limits and system-wide IPv6 or ICMPv6 settings.
- [Routes and ARP](osquery-tables-networking-darwin/routes_arp/routes_arp.md) reads Darwin route messages, converts socket addresses into table values, and exposes route and ARP-cache records.

These are the complete sub-module documents generated for the supplied component set; the links above use their verified snake_case paths.

## Purpose and Scope

This module is Darwin-specific. It supplies platform implementations for networking tables while reusing shared POSIX networking helpers for interface details, address formatting, netmask conversion, and MAC-address conversion.

The implementation is read-only: it does not alter routes, interfaces, kernel settings, or the ARP cache. Failures in an individual kernel query are logged or represented by an empty, fallback, or default-valued column rather than causing the entire table scan to fail.

## Architecture Overview

```mermaid
flowchart TD
    QueryEngine["osquery SQL Query Engine"] --> TableGenerators["Darwin Networking Table Generators"]
    TableGenerators --> InterfaceIPv6["IPv6 Interface Generator"]
    TableGenerators --> Routes["Route Generator"]
    TableGenerators --> Arp["ARP Cache Generator"]
    InterfaceIPv6 --> PosixInterfaces["POSIX Interface Helpers"]
    InterfaceIPv6 --> DarwinSysctl["Darwin IPv6 sysctl"]
    InterfaceIPv6 --> DarwinIoctl["IPv6 interface ioctl"]
    Routes --> IfAddrs["getifaddrs interface map"]
    Routes --> RouteSysctl["Darwin route sysctl"]
    Routes --> PosixUtils["POSIX address and MAC helpers"]
    DarwinSysctl --> Rows["Query rows"]
    DarwinIoctl --> Rows
    RouteSysctl --> Rows
    PosixUtils --> Rows
```

## Component Responsibilities

### Interface IPv6

`interface_ip.cpp` defines the `in6_ndireq` integration used to query an interface's IPv6 neighbor-discovery information. For each interface returned by the shared POSIX interface enumerator, the generator:

1. Opens an IPv6 datagram socket.
2. Uses `SIOCGIFINFO_IN6` to obtain the interface hop limit.
3. Falls back to the Darwin `IPV6CTL_DEFHLIM` sysctl when an interface-specific hop limit is unavailable.
4. Reads forwarding, ICMPv6 redirect acceptance, and router-advertisement acceptance from Darwin network sysctls.
5. Emits one row associated with the interface name.

Darwin does not expose all of these settings at interface scope, so the forwarding and acceptance values are read from system-level sysctl objects for every interface row.

### Routes and ARP

`routes.cpp` defines the Darwin route-message structures and address traversal used by the route and ARP-cache generators. It builds an interface-index-to-name map from `getifaddrs`, then reads route tables through `PF_ROUTE` sysctl requests.

For route rows, the implementation extracts destination, gateway, flags, MTU, hop count, route type, and netmask. Default IPv4 and IPv6 destinations receive a netmask value of `0`. Darwin does not provide the source and metric values expected by the generic table shape, so those fields are emitted as an empty string and `0`, respectively.

For ARP rows, link-layer route entries are restricted to IPv4 destinations and expose the address, MAC address, and permanence status. Entries without a link-layer address are represented with the MAC value `incomplete`.

## Data Flow

```mermaid
sequenceDiagram
    participant SQL as "SQL Query"
    participant Gen as "Darwin Table Generator"
    participant Kernel as "Darwin Networking APIs"
    participant Helpers as "POSIX Helpers"

    SQL->>Gen: Request networking table rows
    Gen->>Helpers: Enumerate interfaces or format addresses
    Helpers-->>Gen: Interface names and normalized values
    Gen->>Kernel: Query sysctl, ioctl, getifaddrs, or route messages
    Kernel-->>Gen: Raw interface or route data
    Gen->>Helpers: Convert socket addresses, masks, and MAC values
    Helpers-->>Gen: SQL-compatible strings and integers
    Gen-->>SQL: Return query rows
```

## Route Type Handling

The route generator recognizes the following Darwin route flags and maps them to table values:

| Darwin flag | Table type |
| --- | --- |
| `RTF_LOCAL` | `local` |
| `RTF_GATEWAY` | `gateway` |
| `RTF_DYNAMIC` | `dynamic` |
| `RTF_MODIFIED` | `modified` |
| `RTF_STATIC` | `static` |
| `RTF_BLACKHOLE` | `blackhole` |
| `RTF_ROUTER` | `router` |
| `RTF_PROXY` | `proxy` |

The link-layer flag `RTF_LLINFO` is handled separately as an ARP-cache source and is exposed as `linklayer` internally rather than as a normal route type.

## Query Constraints and Error Behavior

The route generator checks the SQL constraint on the `type` column before requesting each route type. A query constrained to a specific type can therefore avoid reading unrelated route-message tables.

The implementation also follows these defensive behaviors:

- An inability to enumerate interfaces produces an empty interface map.
- An inability to size or read a Darwin route table skips that route category.
- An IPv6 socket or interface ioctl failure logs a verbose diagnostic and uses the system hop-limit fallback where possible.
- Unsupported or absent route addresses are omitted from the corresponding row fields.
- Non-IPv4 link-layer entries are excluded from the ARP result.

## Platform Dependencies

The module relies on Darwin headers and kernel interfaces for route and IPv6 data, including `net/route.h`, `net/if_dl.h`, `netinet6/nd6.h`, `sys/sysctl.h`, and `SIOCGIFINFO_IN6`. It also depends on shared POSIX networking utilities and table abstractions supplied elsewhere in osquery.

The module does not define a portable networking abstraction by itself. Linux and Windows behavior is implemented by their respective networking table modules, while common interface and conversion behavior is shared through POSIX helpers.

## Maintenance Notes

Changes to Darwin kernel structures should be validated against the supported macOS SDKs because route-message layouts, address lengths, and sysctl identifiers are platform-sensitive. When adding a field, preserve the existing fallback behavior and confirm that socket-address traversal remains aligned with `sa_len` for every address family.
