# Utils

The Utils module provides the platform-aware networking helpers used by the POSIX networking tables. It converts IPv4 and IPv6 socket addresses into numeric text, calculates CIDR prefix lengths from network masks, and formats six-byte hardware addresses as colon-separated hexadecimal strings.

The module is intentionally small and procedural. It does not own interfaces or sockets beyond the short-lived Linux lookup socket used to obtain a hardware address. Its callers supply operating-system networking structures, and the helpers return normalized strings or a numeric prefix length.

## Source Files

- [`utils.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/posix/utils.h) declares the public helper functions and the `AF_INTERFACE` platform alias.
- [`utils.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/posix/utils.cpp) implements address conversion, netmask calculation, and platform-specific MAC lookup.

## Responsibilities

| Responsibility | Public helper | Result |
|---|---|---|
| Numeric IPv4 or IPv6 rendering | `ipAsString` | An address such as `192.0.2.10` or an IPv6 textual representation |
| IPv4 convenience conversion | `ipAsString` for `in_addr` | A numeric IPv4 string |
| Prefix-length calculation | `netmaskFromIP` | The number of leading one bits in an IPv4 or IPv6 address mask |
| Hardware-address rendering | `macAsString` | A six-byte address formatted as `xx:xx:xx:xx:xx:xx` |
| Missing or unsupported MAC handling | `macAsString` for `ifaddrs` | `00:00:00:00:00:00` |

## Architecture Overview

The module sits between operating-system networking structures and higher-level table row construction. Interface enumeration is performed elsewhere; Utils interprets the structures associated with each interface.

```mermaid
flowchart LR
    InterfaceData["Interface data from POSIX APIs"] --> AddressHelpers["Address helpers"]
    AddressHelpers --> IpText["Numeric IP text"]
    AddressHelpers --> PrefixLength["CIDR prefix length"]
    InterfaceData --> MacHelper["MAC helper"]
    MacHelper --> LinuxLookup["Linux ioctl lookup"]
    MacHelper --> LinkLayer["BSD or macOS link-layer data"]
    LinuxLookup --> MacText["Colon-separated MAC text"]
    LinkLayer --> MacText
```

## Public Interface

The declarations are in the `osquery::tables` namespace:

```cpp
std::string ipAsString(const struct sockaddr* in);
std::string ipAsString(const struct in_addr* in);
std::string macAsString(const struct ifaddrs* addr);
std::string macAsString(const char* addr);
int netmaskFromIP(const struct sockaddr* in);
```

The overloads accept pointers to native structures rather than copying or wrapping them. Callers therefore need to provide valid structures for the duration of the call. The module does not expose ownership or lifetime management for those structures.

## Address Rendering

### Socket Address Conversion

`ipAsString(const sockaddr*)` determines the address size from `sa_family`:

- `AF_INET` is interpreted as `sockaddr_in`.
- Every other family is treated as `sockaddr_in6`.

It then calls `getnameinfo` with `NI_NUMERICHOST`, which prevents reverse DNS resolution and requests numeric output. If conversion fails, the helper returns an empty string. Successful output is copied into a `std::string` and trimmed with Boost's string trimming utility.

```mermaid
flowchart TD
    Start["Receive sockaddr"] --> Family["Inspect sa_family"]
    Family -->|"AF_INET"| IPv4Size["Use sockaddr_in size"]
    Family -->|"Other family"| IPv6Size["Use sockaddr_in6 size"]
    IPv4Size --> Numeric["Call getnameinfo with NI_NUMERICHOST"]
    IPv6Size --> Numeric
    Numeric -->|"Failure"| Empty["Return empty string"]
    Numeric -->|"Success"| Trim["Trim returned text"]
    Trim --> Address["Return numeric address"]
```

The implementation is designed for the IPv4 and IPv6 addresses used by the POSIX networking tables. Unsupported or unexpected address families should be filtered by callers before invoking this helper, because non-IPv4 families follow the IPv6-size branch.

### IPv4 Convenience Overload

`ipAsString(const in_addr*)` builds a temporary `sockaddr_in`, copies the supplied IPv4 address into `sin_addr`, sets the family to `AF_INET`, and clears the port. It delegates the final formatting to the `sockaddr` overload so numeric formatting remains consistent.

On macOS, the implementation conditionally initializes `sin_len` under `__MAC__`. This preserves the native socket-address shape expected by the platform-specific networking APIs.

## Netmask Conversion

`netmaskFromIP(const sockaddr*)` returns a prefix length by counting consecutive one bits from the most significant side of each address byte.

- For `AF_INET6`, it scans all 16 bytes of `sin6_addr`.
- Otherwise, it scans the four bytes of the IPv4 `sin_addr`.
- `addBits` examines each byte from bit 7 through bit 0 and stops at the first zero.

```mermaid
flowchart TD
    MaskInput["Receive sockaddr containing a mask"] --> MaskFamily["Inspect address family"]
    MaskFamily -->|"AF_INET6"| ScanSixteen["Scan 16 IPv6 bytes"]
    MaskFamily -->|"Other family"| ScanFour["Scan 4 IPv4 bytes"]
    ScanSixteen --> Count["Count leading one bits"]
    ScanFour --> Count
    Count --> Prefix["Return prefix length"]
```

For conventional contiguous network masks, the result is the expected CIDR prefix length, from 0 through 32 for IPv4 or 0 through 128 for IPv6. The algorithm does not validate that all one bits precede all zero bits; a non-contiguous mask is therefore represented by the number of leading one bits only.

## MAC Address Formatting

### Raw Hardware Address

`macAsString(const char*)` reads exactly six bytes and formats each byte as two lowercase hexadecimal digits. Bytes are separated by colons, producing the canonical six-octet form:

```text
00:11:22:33:44:55
```

Each byte is converted through `uint8_t` before integer formatting, preventing sign extension from affecting the displayed value.

### Interface Address

`macAsString(const ifaddrs*)` first handles missing interface data:

- A null `ifa_addr` returns `00:00:00:00:00:00`.
- On Linux, a null `ifa_name` also returns the blank MAC value.

On Linux, the helper obtains the hardware address through an `AF_INET` datagram socket and the `SIOCGIFHWADDR` ioctl. The interface name is copied into an `ifreq`, the lookup socket is closed immediately after the ioctl, and the returned `sa_data` is formatted by the raw six-byte overload. Socket creation failure returns the blank MAC value.

On macOS and other non-Linux paths represented by the implementation, the helper treats `ifa_addr` as a `sockaddr_dl`. It requires `sdl_alen` to equal six, then reads the address after the interface-name portion (`sdl_nlen`). Other link-layer address sizes return the blank MAC value.

```mermaid
sequenceDiagram
    participant Caller
    participant Utils
    participant OS as Operating system
    Caller->>Utils: macAsString(ifaddrs)
    alt Missing address data
        Utils-->>Caller: Blank MAC value
    else Linux
        Utils->>OS: Create datagram socket
        Utils->>OS: Query SIOCGIFHWADDR
        OS-->>Utils: Six-byte hardware address
        Utils->>OS: Close lookup socket
        Utils-->>Caller: Formatted MAC text
    else macOS or BSD-style path
        Utils->>Utils: Read sockaddr_dl payload
        Utils-->>Caller: Formatted MAC text
    end
```

## Platform Behavior

The header defines `AF_INTERFACE` as a platform alias:

- Linux maps it to `AF_PACKET`.
- Other supported platforms map it to `AF_LINK`.

The implementation also defines `AF_LINK` as `AF_PACKET` on Linux so code can use a common link-layer concept while compiling against platform-specific headers. Header inclusion is conditional for Linux, FreeBSD, and Apple environments, covering interface, Internet, ioctl, and link-layer structures where they are available.

| Platform path | Interface address representation | MAC lookup strategy |
|---|---|---|
| Linux | Linux interface and packet structures | `SIOCGIFHWADDR` through a temporary datagram socket |
| macOS | BSD link-layer structures | Read six bytes from `sockaddr_dl` |
| FreeBSD-compatible path | BSD link-layer structures | Read six bytes from `sockaddr_dl` |

## Error And Fallback Semantics

The helpers use simple return-value fallbacks rather than exceptions:

- IP conversion failure returns `""`.
- Missing interface address, missing Linux interface name, socket creation failure, unsupported MAC length, or other unavailable MAC data returns `"00:00:00:00:00:00"`.
- Netmask conversion returns the calculated count and does not report malformed masks separately.

Callers should distinguish an empty IP string from a blank MAC sentinel when constructing table rows. The blank MAC value represents unavailable or unsupported link-layer data, not necessarily a real all-zero hardware address.

## Data Flow In A Networking Table

A typical consumer obtains interface records, selects an address family, and uses Utils to normalize the values before emitting a row.

```mermaid
flowchart TD
    Enumerate["Enumerate interfaces"] --> Record["Read ifaddrs record"]
    Record --> IpCheck{{"Has IP address?"}}
    IpCheck -->|"Yes"| IpConvert["ipAsString"]
    IpCheck -->|"No"| IpEmpty["Store empty IP value"]
    Record --> Mask["Read network mask"]
    Mask --> PrefixConvert["netmaskFromIP"]
    Record --> MacConvert["macAsString"]
    IpConvert --> Row["Assemble networking row"]
    IpEmpty --> Row
    PrefixConvert --> Row
    MacConvert --> Row
```

## Dependencies

The module relies on:

- POSIX socket structures and address-family constants from platform networking headers.
- `getnameinfo` and `NI_NUMERICHOST` for numeric address conversion.
- `ifaddrs` records supplied by the operating system.
- Linux `socket`, `ioctl`, `SIOCGIFHWADDR`, and `close` for hardware-address lookup.
- BSD or macOS `sockaddr_dl` fields for link-layer address extraction.
- Boost string trimming for normalization of `getnameinfo` output.
- C++ standard library streams and strings for MAC formatting and return values.

These are implementation dependencies, not separately owned runtime services. Utils performs no DNS query, persistent storage operation, configuration read, or network connection to a remote endpoint.

## Operational Considerations

- Numeric IP conversion avoids reverse-DNS latency because it explicitly requests `NI_NUMERICHOST`.
- Linux MAC lookup creates a short-lived socket for each successful lookup; callers that process many interfaces should avoid redundant calls where possible.
- The implementation assumes the supplied pointers reference correctly typed native structures and does not perform null checks on the IP or netmask pointer arguments.
- The raw MAC formatter assumes at least six readable bytes.
- The helper is intended for POSIX networking table code and is not a general-purpose parser or validator for arbitrary socket families.

## Summary

Utils is the normalization layer for POSIX networking data. It keeps platform-specific address handling behind a small API, provides deterministic numeric IP and MAC representations, calculates network prefix lengths, and degrades predictably when link-layer data is unavailable. Higher-level networking table code can therefore focus on interface enumeration and row construction rather than operating-system-specific address layouts.
