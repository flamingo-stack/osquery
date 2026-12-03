# Osquery Tables Networking Posix

The Osquery Tables Networking Posix module implements portable networking-table primitives for POSIX platforms. It supplies the shared logic used to enumerate interface addresses and link details, expose resolver configuration, convert native socket structures into query-friendly values, and normalize platform differences between Linux, macOS, and FreeBSD.

The module is a source-level component of osquery rather than a separately published artifact. The repository graph records no pinned upstream or downstream artifact relationship for this module; coverage is partial, so the absence of recorded consumers is not proof that no external integration exists.

## Purpose and Scope

The module supports three closely related responsibilities:

- **Resolver discovery**: reads the process-default resolver state and emits nameservers, sort lists, and search domains.
- **Interface discovery**: walks `getifaddrs`, emits IPv4 and IPv6 addresses, and collects link metadata such as flags, MTU, packet counters, errors, drops, MAC address, and link speed where the platform exposes it.
- **Native-value conversion**: converts `sockaddr`, `in_addr`, and link-layer structures into stable string and prefix-length representations.

Platform-specific networking tables build on this shared implementation. Linux adds sysfs, ioctl, ethtool, and rtnetlink-compatible structures; Apple and FreeBSD use BSD interface metadata and media ioctls.

## Architecture Overview

```mermaid
flowchart LR
    QueryEngine["osquery query engine"] --> InterfaceTables["Interface table generators"]
    QueryEngine --> ResolverTable["DNS resolver table generator"]
    InterfaceTables --> IfAddrs["getifaddrs"]
    InterfaceTables --> PlatformIO["Platform ioctl and sysfs APIs"]
    ResolverTable --> ResolverState["libresolv default state"]
    InterfaceTables --> Conversion["Networking conversion utilities"]
    ResolverTable --> Conversion
    Conversion --> QueryRows["Normalized query rows"]
    PlatformIO --> QueryRows
    ResolverState --> QueryRows
```

The table generators are deliberately separated from conversion helpers. Generators understand osquery row schemas and query constraints, while the utility layer handles address-family details and platform-specific link-layer representations.

## Sub-Modules and Detailed Documentation

The detailed files below provide the implementation-level view of each cohesive area.

### DNS Resolvers

The [DNS Resolvers](dns_resolvers/dns_resolvers.md) sub-module reads the default resolver state through libresolv and emits nameserver, sort-list, and search-domain rows. Namespace-constrained queries are delegated through the platform table-container IPC path.

### Interfaces

The [Interfaces](interfaces/interfaces.md) sub-module contains the address and interface-detail generators. It uses `getifaddrs` as the common enumeration mechanism, then selects Linux or BSD-family metadata paths for counters, flags, physical properties, and link speed.

### Utilities

The [Utilities](utils/utils.md) sub-module provides address formatting, netmask calculation, and MAC-address extraction. It is shared by both resolver and interface generation paths.

## End-to-End Data Flow

```mermaid
flowchart TD
    Start["Table query"] --> Context["Query context"]
    Context --> AddressWalk["Enumerate native networking records"]
    AddressWalk --> FamilyCheck{{"Supported address family?"}}
    FamilyCheck -->|"IPv4 or IPv6"| AddressRow["Build address row"]
    FamilyCheck -->|"Link-layer entry"| DetailRow["Build interface-detail row"]
    Context --> ResolverCheck{{"Resolver table?"}}
    ResolverCheck -->|"Yes"| ResolverInit["Initialize resolver state"]
    ResolverInit --> ResolverRows["Build resolver rows"]
    AddressRow --> Normalize["Normalize addresses and masks"]
    DetailRow --> Normalize
    ResolverRows --> Normalize
    Normalize --> Result["Return QueryData"]
```

## Platform Behavior

### Linux

Linux interface details use `rtnl_link_stats` counters when link metadata is available. MTU, metric, hardware type, driver bus information, and optional link speed are obtained with socket ioctls. Kernel flags are combined with values read from `/sys/class/net/<interface>/flags`; the sysfs-only flag bits are removed before the sysfs values are merged. Linux does not implement the interface `last_change` value in this module and reports `-1`.

### macOS and FreeBSD

Apple and FreeBSD use `if_data` for counters, MTU, metric, type, drops, collisions, and last-change time. When the query requests `link_speed`, the implementation uses `SIOCGIFMEDIA` and maps Ethernet media subtypes to megabits per second. Link-layer addresses are read from `sockaddr_dl`.

### Resolver Namespace Handling

The resolver generator checks the query context for a namespace constraint. With a constraint it invokes the namespace-aware table-container path; otherwise it uses the normal process resolver state and a glog-backed logger. Resolver state is closed after rows are collected.

## Query and Conversion Semantics

- IPv4 and IPv6 addresses are rendered numerically with `getnameinfo`, avoiding reverse-DNS names.
- Prefix lengths are derived by counting contiguous high-order one bits in IPv4 or IPv6 netmasks.
- Missing link-layer data is represented by the stable zero MAC address `00:00:00:00:00:00`.
- Resolver rows use `type` values `nameserver`, `sortlist`, or `search`.
- Resolver rows include resolver options and a namespace identifier value of `0` for the default namespace path.
- Expensive link-speed discovery is conditional on whether the query uses the `link_speed` column.
- Native unsigned values are widened before conversion to osquery integer strings to avoid sign-extension errors.

## Error and Resource Handling

Failure to initialize libresolv, enumerate interfaces, open a socket, or obtain optional ioctl data does not abort the entire table. The generators return an empty result for failed top-level enumeration and retain partial rows when optional metadata is unavailable. Interface lists returned by `getifaddrs` are released with `freeifaddrs`; resolver state is released with `res_close`; opened sockets are closed after ioctl operations.

## Maintenance Considerations

Changes to this module should preserve the separation between row generation and native-structure conversion. New platform fields should be guarded by the platform headers that define them, and optional metadata should retain a deterministic fallback. Changes to column behavior should be checked against query-context column usage, namespace handling, and both address families.

The module depends conceptually on osquery core table types and query context, filesystem access for Linux sysfs flags, logging, and the platform table-container IPC support. Those facilities are supplied elsewhere in the repository and are not duplicated here.

## Component Inventory

The source components are grouped as follows:

- **DNS resolver state**: `__res_state` in `dns_resolvers.cpp`.
- **Interface enumeration and metrics**: `ifaddrs`, `if_data`, `rtnl_link_stats`, `ifreq`, `ethtool_cmd`, `ethtool_drvinfo`, and `ifmediareq` in `interfaces.cpp`.
- **Address and link-layer conversion**: `sockaddr`, `sockaddr_in`, `sockaddr_in6`, `sockaddr_dl`, and `ifreq` in `utils.h` and `utils.cpp`.
