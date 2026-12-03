# Interface IPv6

The Interface IPv6 sub-module implements the Darwin-specific IPv6 interface table. It enumerates interfaces through the shared POSIX interface helper, reads interface hop-limit information through `SIOCGIFINFO_IN6`, and reads host-wide IPv6 and ICMPv6 settings through Darwin `sysctl` objects.

## Core Component

The implementation is in `osquery/tables/networking/darwin/interface_ip.cpp` and centers on `osquery.osquery.tables.networking.darwin.interface_ip::in6_ndireq`. The surrounding generator functions synchronously produce one row per interface:

- `genInterfaceIpv6` collects interface details and returns `QueryData`.
- `genIpv6FromIntf` creates one row for a named interface.
- `getSysIpv6Config` maps supported attribute names to Darwin MIB identifiers.

## Processing Flow

```mermaid
flowchart TD
    Query["IPv6 table query"] --> Discover["Discover interfaces"]
    Discover --> Generate["Generate one row per interface"]
    Generate --> Socket["Open IPv6 datagram socket"]
    Socket --> Ioctl["Read SIOCGIFINFO_IN6"]
    Ioctl --> Hop["Use interface hop limit"]
    Ioctl --> Fallback["Read default hop limit from sysctl"]
    Hop --> Settings["Read host IPv6 settings"]
    Fallback --> Settings
    Settings --> Emit["Emit QueryData row"]
```

For each interface, the implementation attempts to read `nd.ndi.chlim`. When that value is unavailable or zero, it falls back to `IPV6CTL_DEFHLIM`. The following system-level values are then added to the row:

| Column | Darwin source | Behavior |
| --- | --- | --- |
| `interface` | Shared interface enumeration | Interface name. |
| `hop_limit` | `SIOCGIFINFO_IN6`, then `IPV6CTL_DEFHLIM` | Effective interface or default hop limit. |
| `forwarding_enabled` | `IPV6CTL_FORWARDING` | Host IPv6 forwarding state. |
| `redirect_accept` | `ICMPV6CTL_REDIRACCEPT` | Host ICMPv6 redirect acceptance state. |
| `rtadv_accept` | `IPV6CTL_ACCEPT_RTADV` | Host router-advertisement acceptance state. |

## Scope and Failure Behavior

The three configuration columns are host-wide values repeated on each interface row because Darwin does not expose all of them at interface scope. A socket or ioctl failure is logged at verbose level and does not discard the row. A failed sysctl read is represented as `-1` through osquery's integer conversion.

The source uses Darwin networking headers, `sysctl`, sockets, and `ioctl`; it does not modify network configuration. For implementation details, see the verified source file at [interface_ip.cpp](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/darwin/interface_ip.cpp).
