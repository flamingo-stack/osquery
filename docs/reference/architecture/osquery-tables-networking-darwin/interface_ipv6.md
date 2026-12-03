# Interface Ipv6

The Interface Ipv6 module implements the Darwin-specific IPv6 interface table for osquery. It walks the interfaces discovered by the shared POSIX networking helpers, reads per-interface IPv6 hop-limit information through a Darwin ioctl, and reads additional IPv6 and ICMPv6 settings through Darwin sysctl objects.

The module is intentionally small: the public table generator coordinates interface enumeration, while the per-interface generator combines interface-local data with system-wide IPv6 configuration.

## Purpose and Scope

The Interface Ipv6 module provides one row for each interface returned by `genInterfaceDetails`. Each row identifies the interface and reports:

- The effective IPv6 hop limit for the interface.
- Whether IPv6 forwarding is enabled according to the system configuration.
- Whether ICMPv6 redirect acceptance is enabled.
- Whether IPv6 router advertisement acceptance is enabled.

The implementation is compiled for Darwin networking support. It uses native Darwin interfaces from `netinet6`, `sysctl`, sockets, and `ioctl`; it does not implement a portable fallback for other operating systems.

## Module Location and Boundary

The module belongs to the Darwin networking table family. Its only implementation component is `in6_ndireq` in `osquery/tables/networking/darwin/interface_ip.cpp`. The function name reflects the Darwin `in6_ndireq` structure used to query interface-level IPv6 information.

The module depends on the shared POSIX interface discovery helper for its input interface list. That helper is outside the supplied component set, so this document describes its contract as used here rather than duplicating its implementation.

## Architecture Overview

```mermaid
flowchart TD
    QueryEngine["osquery table query"] --> TableGenerator["genInterfaceIpv6"]
    TableGenerator --> InterfaceDiscovery["genInterfaceDetails"]
    InterfaceDiscovery --> InterfaceRows["Interface names"]
    InterfaceRows --> PerInterface["genIpv6FromIntf"]
    PerInterface --> IocQuery["Darwin IPv6 ioctl"]
    PerInterface --> SysctlQuery["Darwin IPv6 sysctl"]
    IocQuery --> RowAssembly["Row assembly"]
    SysctlQuery --> RowAssembly
    RowAssembly --> QueryResults["QueryData results"]
```

`genInterfaceIpv6` owns result collection. `genIpv6FromIntf` owns the work for one interface. The ioctl supplies the interface-specific hop limit when available, while sysctl supplies the default hop limit and the remaining configuration values.

## Core Components

### IPv6 Interface Generator

`osquery.osquery.tables.networking.darwin.interface_ip::in6_ndireq` is the module's core implementation component. In the source file, it is represented by the following functions and private data:

- `genInterfaceIpv6(QueryContext& context)` iterates over interface details and returns the completed `QueryData` collection.
- `genIpv6FromIntf(const std::string& iface, QueryData& results)` creates one result row for a named interface.
- `getSysIpv6Config(const std::string& attr)` maps a supported attribute name to a Darwin MIB and reads its integer value.
- `kIpv6SysctlObjects` maps logical configuration names to protocol and object identifiers.

The component is not a long-running service. It performs synchronous discovery each time the table is queried.

## Configuration Attributes

The private `kIpv6SysctlObjects` map supports four logical attributes:

| Attribute | Protocol family or protocol | Darwin object | Role |
| --- | --- | --- | --- |
| `forwarding_enabled` | `IPPROTO_IPV6` | `IPV6CTL_FORWARDING` | Reports whether IPv6 forwarding is enabled. |
| `redirect_accept` | `IPPROTO_ICMPV6` | `ICMPV6CTL_REDIRACCEPT` | Reports whether ICMPv6 redirects are accepted. |
| `hop_limit` | `IPPROTO_IPV6` | `IPV6CTL_DEFHLIM` | Provides the system default IPv6 hop limit. |
| `rtadv_accept` | `IPPROTO_IPV6` | `IPV6CTL_ACCEPT_RTADV` | Reports whether router advertisements are accepted. |

An unknown attribute is rejected by `getSysIpv6Config`, which logs a verbose message and returns `-1`. In the current implementation, all callers use names present in the map.

## Query and Data Flow

```mermaid
sequenceDiagram
    participant Engine as Query Engine
    participant Table as genInterfaceIpv6
    participant Discovery as genInterfaceDetails
    participant Interface as genIpv6FromIntf
    participant Kernel as Darwin Kernel
    participant Results as QueryData
    Engine->>Table: Request IPv6 interface rows
    Table->>Discovery: Enumerate interface details
    Discovery-->>Table: Interface records
    loop For each interface
        Table->>Interface: Pass interface name
        Interface->>Kernel: Open AF_INET6 datagram socket
        Kernel-->>Interface: Socket descriptor or failure
        Interface->>Kernel: SIOCGIFINFO_IN6 with in6_ndireq
        Kernel-->>Interface: Interface hop limit or failure
        Interface->>Kernel: Read IPv6 and ICMPv6 sysctl values
        Kernel-->>Interface: Integer configuration values
        Interface->>Results: Append one row
    end
    Table-->>Engine: Return QueryData
```

The socket and ioctl are attempted independently for each interface. A failure to open the socket or retrieve interface information does not discard the row; it causes the implementation to use the system default hop limit instead.

## Per-Interface Processing

For each interface name, `genIpv6FromIntf` follows this process:

1. Initialize the interface hop limit to zero.
2. Open an IPv6 datagram socket with `socket(AF_INET6, SOCK_DGRAM, 0)`.
3. If the socket opens, copy the interface name into an `in6_ndireq` request structure.
4. Call `ioctl` with `SIOCGIFINFO_IN6` to obtain Darwin interface IPv6 information.
5. Use `nd.ndi.chlim` when the ioctl returns a nonzero hop limit.
6. Otherwise, read `IPV6CTL_DEFHLIM` through the `hop_limit` sysctl mapping.
7. Read `forwarding_enabled`, `redirect_accept`, and `rtadv_accept` through sysctl.
8. Set the `interface` column and append the row to `results`.
9. Close the socket after the ioctl attempt.

```mermaid
flowchart TD
    Start["Start interface processing"] --> Init["Initialize interface hop limit to zero"]
    Init --> Open["Open IPv6 datagram socket"]
    Open --> SocketOk{{"Socket opened?"}}
    SocketOk -->|"Yes"| Ioctl["Run SIOCGIFINFO_IN6"]
    SocketOk -->|"No"| DefaultLimit["Use system default hop limit"]
    Ioctl --> IoctlOk{{"Ioctl succeeded?"}}
    IoctlOk -->|"Yes"| InterfaceLimit["Read nd.ndi.chlim"]
    IoctlOk -->|"No"| DefaultLimit
    InterfaceLimit --> LimitSet{{"Nonzero interface limit?"}}
    LimitSet -->|"Yes"| Config["Read remaining sysctl values"]
    LimitSet -->|"No"| DefaultLimit
    DefaultLimit --> Config
    Config --> Append["Append interface row"]
    Append --> Close["Close socket when opened"]
    Close --> Finish["Finish interface"]
```

## Output Schema

The row assembled by `genIpv6FromIntf` contains these columns:

| Column | Value source | Value behavior |
| --- | --- | --- |
| `interface` | Input from `genInterfaceDetails` | The interface name passed to the generator. |
| `hop_limit` | Interface ioctl, then `IPV6CTL_DEFHLIM` | Uses the interface hop limit if nonzero; otherwise uses the system default. A failed sysctl read produces `-1`. |
| `forwarding_enabled` | `IPV6CTL_FORWARDING` | Integer sysctl result, or `-1` when the read fails. |
| `redirect_accept` | `ICMPV6CTL_REDIRACCEPT` | Integer sysctl result, or `-1` when the read fails. |
| `rtadv_accept` | `IPV6CTL_ACCEPT_RTADV` | Integer sysctl result, or `-1` when the read fails. |

The implementation stores values with the osquery `INTEGER` conversion before placing them in the row. The result collection is returned as `QueryData` after all discovered interfaces have been processed.

## Error Handling and Diagnostics

The module preserves partial results and uses verbose logging for recoverable operating-system failures:

- If the IPv6 socket cannot be opened, it logs `Cannot open inet6 socket` and continues with the system default hop limit.
- If `SIOCGIFINFO_IN6` fails, it logs an interface-specific message and continues with the system default hop limit.
- If a sysctl name is not in the private map, it logs `No such sysctl object identifier` and returns `-1`.
- If a sysctl system call fails, `getSysIpv6Config` returns `-1`.

There is no exception-based error path in the supplied implementation, and one failed interface does not prevent subsequent interfaces from being processed.

## Resource Management

The implementation creates one IPv6 datagram socket per interface. When socket creation succeeds, it closes the descriptor after the ioctl operation, including when the ioctl itself fails. Sysctl reads use stack-local storage for the integer value and do not create persistent resources.

## Platform Considerations

The source includes Darwin-specific headers and constants, including `netinet6/nd6.h`, `SIOCGIFINFO_IN6`, and the `CTL_NET`/`PF_INET6` MIB layout. The `prf_ra` macro around the `nd6.h` include is a C++ compatibility workaround for a header symbol collision. The comments in the implementation also note that Darwin does not expose some configurations at the interface level; those values are therefore read from system-wide sysctl objects for every interface row.

Consequently, the `forwarding_enabled`, `redirect_accept`, and `rtadv_accept` columns should be interpreted as host configuration values repeated on each interface row, not as independent per-interface settings.

## End-to-End Behavior

```mermaid
flowchart LR
    Request["Table query"] --> Discover["Discover interfaces"]
    Discover --> Iterate["Process each interface"]
    Iterate --> Local["Read interface hop limit"]
    Iterate --> Global["Read host IPv6 settings"]
    Local --> Normalize["Convert values to integer columns"]
    Global --> Normalize
    Normalize --> Emit["Emit one row per interface"]
```

The module therefore combines two scopes of information in one table: interface-scoped hop-limit data and host-scoped IPv6 configuration. This design allows a query to correlate the effective interface hop limit with the host's forwarding, redirect, and router-advertisement behavior without requiring separate table lookups.

## Maintenance Notes

Changes to the output columns require corresponding updates to the row assembly in `genIpv6FromIntf` and to any table schema registered elsewhere in the Darwin networking table implementation. Changes to supported sysctl attributes should update both `kIpv6SysctlObjects` and the attribute iteration in `genIpv6FromIntf`.

When modifying platform constants or ioctl structures, preserve the Darwin header compatibility workaround and verify behavior on each supported Darwin architecture. When modifying interface discovery, confirm that the interface name supplied to `in6_ndireq.ifname` remains compatible with the fixed-size kernel field.
