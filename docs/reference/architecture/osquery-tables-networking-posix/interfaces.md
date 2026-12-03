# Interfaces

The Interfaces module implements POSIX network-interface discovery for osquery. It converts operating-system interface data into `QueryData` rows containing interface addresses, link metadata, traffic counters, flags, and platform-specific physical details.

Its implementation is in [`osquery/tables/networking/posix/interfaces.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/posix/interfaces.cpp), with generator declarations in [`interfaces.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/posix/interfaces.h).

## Purpose And Scope

The module has two query-generation paths:

- `genInterfaceAddresses` enumerates IPv4 and IPv6 address records from `getifaddrs` and delegates row construction to `genAddressesFromAddr`.
- `genInterfaceDetails` enumerates link-level records from `getifaddrs` and delegates row construction to `genDetailsFromAddr`.

The implementation is shared by Linux and Apple or FreeBSD builds. Conditional compilation selects the appropriate kernel structures, ioctl operations, interface-speed mechanisms, and flag handling for each platform.

## Architecture Overview

```mermaid
flowchart TD
    QueryEngine["osquery query engine"] --> AddressGenerator["genInterfaceAddresses"]
    QueryEngine --> DetailsGenerator["genInterfaceDetails"]
    AddressGenerator --> GetIfAddrs["getifaddrs"]
    DetailsGenerator --> GetIfAddrs
    GetIfAddrs --> AddressRows["genAddressesFromAddr"]
    GetIfAddrs --> DetailRows["genDetailsFromAddr"]
    AddressRows --> QueryData["QueryData address rows"]
    DetailRows --> QueryDataDetails["QueryData detail rows"]
    DetailRows --> PosixUtils["POSIX networking utilities"]
    DetailRows --> KernelApis["socket and ioctl APIs"]
    DetailRows --> Sysfs["Linux sysfs flags"]
```

The module is a table-layer adapter rather than a persistent service. Each generator obtains a fresh interface snapshot, builds rows, releases the `ifaddrs` list with `freeifaddrs`, and returns the result to the caller.

## Component Responsibilities

### Address Enumeration

`genInterfaceAddresses` performs the following steps:

1. Calls `getifaddrs`.
2. Returns an empty result if enumeration fails or produces no list.
3. Skips entries without an address.
4. Keeps only `AF_INET` and `AF_INET6` entries.
5. Calls `genAddressesFromAddr` for each retained entry.
6. Releases the enumeration list before returning.

`genAddressesFromAddr` creates one row per address record. It records the interface name, address, and netmask when available. The destination address is classified as `broadcast` when the interface has `IFF_BROADCAST`; otherwise it is classified as `point_to_point`. The row type is currently initialized to `unknown`.

### Link Detail Enumeration

`genInterfaceDetails` also calls `getifaddrs`, but selects link-detail records instead of IP address records. Entries with a non-null address are skipped unless their address family is `AF_INTERFACE`. The remaining records are passed to `genDetailsFromAddr`.

The detail builder always attempts to provide the interface name and MAC address. When interface data and a name are available, it adds counters and link properties. If those prerequisites are absent, the partially populated row is still appended.

### Numeric Conversion Helpers

The implementation uses two local conversion helpers:

- `INTEGER_FROM_UCHAR` widens an unsigned byte to a 16-bit integer before serializing it with the table `INTEGER` conversion.
- `BIGINT_FROM_UINT32` widens a 32-bit unsigned counter to a 64-bit integer before serializing it with the table `BIGINT` conversion.

The widening avoids sign-extension when operating-system values are represented by unsigned types.

## Data Flow

```mermaid
flowchart LR
    Kernel["Kernel interface state"] --> IfAddrs["ifaddrs records"]
    IfAddrs --> AddressFilter{{"IPv4 or IPv6?"}}
    AddressFilter -->|"yes"| AddressBuilder["Address row builder"]
    AddressFilter -->|"no"| Discard["Skip record"]
    IfAddrs --> DetailFilter{{"Link detail record?"}}
    DetailFilter -->|"yes"| DetailBuilder["Detail row builder"]
    DetailFilter -->|"no"| DiscardDetail["Skip record"]
    AddressBuilder --> AddressResult["Address QueryData"]
    DetailBuilder --> DetailResult["Detail QueryData"]
```

The two result sets are independent. An interface can therefore produce multiple address rows while producing a separate link-details row.

## Address Row Semantics

Address rows are populated from `struct ifaddrs`:

| Field | Source and behavior |
| --- | --- |
| `interface` | `ifa_name` |
| `address` | `ifa_addr`, converted through the POSIX address-formatting utility |
| `mask` | `ifa_netmask`, when present |
| `broadcast` | `ifa_dstaddr` when `IFF_BROADCAST` is set |
| `point_to_point` | `ifa_dstaddr` when it is not classified as broadcast |
| `type` | Set to `unknown` by this implementation |

The address generator checks pointers before conversion, so an absent netmask or destination address does not prevent a row from being returned.

## Detail Row Semantics

The detail builder populates the following logical groups of fields:

- Identity: `interface` and `mac`.
- Counters: `ipackets`, `opackets`, `ibytes`, `obytes`, `ierrors`, `oerrors`, `idrops`, `odrops`, and `collisions`.
- Link configuration: `mtu`, `metric`, `type`, `flags`, and `link_speed`.
- Hardware location: `pci_slot` on Linux when driver information is available.
- Change tracking: `last_change` where the platform supplies it.

Linux obtains counters from `rtnl_link_stats` attached to the interface record. It initializes `mtu`, `metric`, and `type`, then attempts to replace them with values returned by `SIOCGIFMTU`, `SIOCGIFMETRIC`, and `SIOCGIFHWADDR`. Linux uses `-1` for `last_change`, because this implementation does not provide a Linux value.

Apple and FreeBSD obtain counters and configuration from `struct if_data`. Their `last_change` value is derived from `ifi_lastchange.tv_sec`; `odrops` is set to zero because the source structure does not provide a corresponding value in this implementation.

## Platform-Specific Behavior

```mermaid
flowchart TD
    Details["genDetailsFromAddr"] --> Platform{{"Build platform?"}}
    Platform -->|"Linux"| LinuxStats["rtnl_link_stats"]
    LinuxStats --> LinuxIoctl["SIOCGIFMTU, SIOCGIFMETRIC, SIOCGIFHWADDR"]
    LinuxIoctl --> Ethtool["ETHTOOL_GSET and ETHTOOL_GDRVINFO"]
    LinuxStats --> LinuxFlags["sysfs flags plus ifa_flags"]
    Platform -->|"Apple or FreeBSD"| BsdStats["struct if_data"]
    BsdStats --> Media["SIOCGIFMEDIA"]
    Media --> Speed["Ethernet media speed"]
```

### Linux

Linux-specific processing:

- Reads packet and byte statistics from `rtnl_link_stats`.
- Uses a datagram socket and interface ioctls for MTU, metric, and hardware type.
- Computes link speed only when the query requests the `link_speed` column. It uses `ETHTOOL_GSET` and rejects the all-bits-set unknown speed value.
- Queries `ETHTOOL_GDRVINFO` for the PCI bus location, using `-1` when the query fails.
- Removes sysfs-managed flags from the initial flag set, then reads `/sys/class/net/<interface>/flags` and merges the supported flag bits back into the result.
- Reports `last_change` as `-1`.

The sysfs read is defensive: missing files, failed reads, short content, invalid hexadecimal text, and unsupported bits do not abort the row.

### Apple And FreeBSD

Apple and FreeBSD processing:

- Reads counters, MTU, metric, type, and last-change time from `struct if_data`.
- Queries link speed only when `link_speed` is selected.
- Uses `SIOCGIFMEDIA` and accepts a speed only for Ethernet media.
- Maps media subtypes to speeds in megabits per second, including 10, 100, 1,000, 2,500, 5,000, and 10,000 Mbps families.
- Uses zero when a supported speed cannot be obtained.

## Query-Time Optimization

Both platform branches initialize `link_speed` to `0`, but the potentially more expensive speed query is guarded by `context.isColumnUsed("link_speed")`. Queries that do not request that column avoid the relevant ethtool or media ioctl. This is the module's explicit column-aware optimization.

## Error Handling And Resource Safety

The module follows a best-effort discovery model:

- `getifaddrs` failure returns an empty `QueryData` result.
- Missing address, mask, destination, name, or data pointers are handled without dereferencing them.
- Socket creation failure leaves optional physical fields at their initialized defaults.
- Failed ioctls preserve defaults or use documented sentinel values such as `-1`.
- Every successful `getifaddrs` call is paired with `freeifaddrs`.
- Temporary sockets opened for Linux, Apple, or FreeBSD queries are closed after use.

This means partial operating-system support or unavailable interface metadata generally results in incomplete rows rather than a failed table query.

## Component Interaction

```mermaid
sequenceDiagram
    participant Caller as Query caller
    participant Generator as Interface generator
    participant OS as Operating system
    participant Utils as POSIX utilities
    participant Rows as QueryData
    Caller->>Generator: Request address or detail rows
    Generator->>OS: getifaddrs
    OS-->>Generator: ifaddrs list
    alt Address query
        Generator->>Utils: Format address and mask
        Utils-->>Generator: Text representations
        Generator->>Rows: Append address row
    else Detail query
        Generator->>Utils: Format MAC address
        Utils-->>Generator: MAC text
        Generator->>OS: Read counters and link properties
        OS-->>Generator: Platform values or ioctl failure
        Generator->>Rows: Append detail row
    end
    Generator->>OS: freeifaddrs
    Generator-->>Caller: QueryData
```

## Dependencies

The implementation directly depends on:

- POSIX networking headers: `ifaddrs`, interface definitions, sockets, and ioctls.
- Linux headers for `ethtool`, netlink link statistics, and socket ioctls.
- Apple or FreeBSD headers for interface media information.
- osquery table types for `QueryData`, `QueryContext`, `Row`, `INTEGER`, and `BIGINT`.
- osquery filesystem helpers for Linux sysfs flag reads.
- osquery networking utilities for IP and MAC formatting.
- osquery conversion helpers for parsing sysfs hexadecimal values.

The module does not maintain durable state and has no recorded upstream artifact dependency in the repository ecosystem metadata.

## Operational Considerations

- Results reflect the host's interface state at query time.
- Address rows can contain multiple rows for one interface because interfaces may have multiple IPv4 or IPv6 addresses.
- Link speed and PCI location are platform- and driver-dependent.
- Linux sysfs flags are available only when the corresponding sysfs path can be read.
- Sentinel values such as `0` and `-1` should be interpreted in the context of the field and platform, not necessarily as measured values.
- The implementation is limited to the POSIX networking path; Windows networking behavior belongs to separate platform modules in the wider module tree.

## Source Reference

- [`interfaces.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/posix/interfaces.cpp)
- [`interfaces.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/posix/interfaces.h)
