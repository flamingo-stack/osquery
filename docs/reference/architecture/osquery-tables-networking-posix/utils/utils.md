# Utilities

The Utilities sub-module normalizes native POSIX networking structures for higher-level table generators. It formats IPv4 and IPv6 addresses, calculates prefix lengths, and produces stable six-octet MAC strings.

## Public Helpers

| Helper | Behavior |
| --- | --- |
| `ipAsString(const sockaddr*)` | Uses `getnameinfo` with `NI_NUMERICHOST`; returns an empty string on conversion failure. |
| `ipAsString(const in_addr*)` | Wraps an IPv4 address in `sockaddr_in` and delegates to the socket-address overload. |
| `netmaskFromIP(const sockaddr*)` | Counts leading one bits across four IPv4 or sixteen IPv6 bytes. |
| `macAsString(const char*)` | Formats six bytes as lowercase `xx:xx:xx:xx:xx:xx`. |
| `macAsString(const ifaddrs*)` | Obtains Linux hardware data through `SIOCGIFHWADDR` or reads BSD link-layer data from `sockaddr_dl`. |

```mermaid
flowchart TD
    Native["Native socket or link structure"] --> IP["ipAsString"]
    Native --> Mask["netmaskFromIP"]
    Native --> MAC["macAsString"]
    IP --> Text["Numeric IP text"]
    Mask --> Prefix["CIDR prefix length"]
    MAC --> Hardware["Colon-separated MAC text"]
```

## Platform Handling

The header defines `AF_INTERFACE` as `AF_PACKET` on Linux and `AF_LINK` elsewhere. Linux MAC lookup uses a short-lived datagram socket and `SIOCGIFHWADDR`; macOS and FreeBSD read six bytes from `sockaddr_dl`. Missing or unsupported MAC data uses `00:00:00:00:00:00` as a sentinel.

The IP formatter treats `AF_INET` as `sockaddr_in` and other families as `sockaddr_in6`, so callers should filter unsupported families before invoking it. Netmask calculation reports the number of leading one bits and does not separately validate non-contiguous masks.

## Ownership and Failure Semantics

The helpers do not take ownership of input pointers. IP conversion failure returns `""`; unavailable MAC data returns the zero-MAC sentinel. The raw MAC overload expects six readable bytes. Linux lookup sockets are closed immediately after the ioctl.

## Core Native Components

The implementation handles `sockaddr`, `sockaddr_in`, `sockaddr_in6`, `sockaddr_dl`, and `ifreq`. It is consumed by interface and resolver table code and does not perform remote network access, persistence, or resolver queries.

## Source

[Header](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/posix/utils.h) and [implementation](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/posix/utils.cpp)
