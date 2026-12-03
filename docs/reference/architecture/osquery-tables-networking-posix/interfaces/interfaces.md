# Interfaces

The Interfaces sub-module enumerates POSIX network interfaces and produces separate address and link-detail result sets. It uses `getifaddrs` for common enumeration and platform-specific structures and ioctls for link metrics.

## Generators

- `genInterfaceAddresses` keeps `AF_INET` and `AF_INET6` entries and builds rows containing interface name, address, mask, broadcast or point-to-point destination, and type.
- `genInterfaceDetails` selects link-layer entries identified by `AF_INTERFACE` and builds rows containing MAC address, counters, flags, MTU, metric, type, link speed, and platform-specific change or hardware fields.

```mermaid
flowchart LR
    Query["Table query"] --> Enumerate["getifaddrs"]
    Enumerate --> AddressFilter{{"IPv4 or IPv6?"}}
    AddressFilter -->|"Yes"| AddressRows["Address rows"]
    Enumerate --> DetailFilter{{"Link detail entry?"}}
    DetailFilter -->|"Yes"| DetailRows["Detail rows"]
    DetailRows --> Platform["Platform APIs"]
    Platform --> DetailRows
```

## Linux Behavior

Linux reads counters from `rtnl_link_stats`, obtains MTU, metric, and hardware type through interface ioctls, and optionally obtains link speed using `ETHTOOL_GSET`. Driver information is queried with `ETHTOOL_GDRVINFO`; unavailable PCI information is represented by `-1`. Sysfs flags from `/sys/class/net/<interface>/flags` are merged with interface flags. Linux reports `last_change` as `-1`.

The link-speed ioctl is performed only when `link_speed` is used by the query. Missing sysfs files, invalid flag text, failed sockets, and failed optional ioctls preserve deterministic defaults rather than failing the table.

## macOS and FreeBSD Behavior

Apple and FreeBSD use `if_data` for counters, MTU, metric, type, and last-change time. Link speed is queried with `SIOCGIFMEDIA` only when requested and is mapped from Ethernet media subtypes. Link-layer MAC values are handled through `sockaddr_dl`.

## Error and Resource Handling

Failure of `getifaddrs` returns an empty result. Missing native pointers are checked before use, optional metadata can be absent, and every successful interface enumeration is paired with `freeifaddrs`. Temporary ioctl sockets are closed after use. Numeric counters are widened before conversion to avoid sign-extension.

## Core Native Components

The implementation uses `ifaddrs`, `if_data`, `rtnl_link_stats`, `ifreq`, `ethtool_cmd`, `ethtool_drvinfo`, and `ifmediareq`. Together they represent common interface records, Linux statistics and ethtool data, and BSD-family media data.

## Source

[Source file](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/posix/interfaces.cpp)
