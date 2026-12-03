# Osquery Tables Networking Linux

## Purpose

The Osquery Tables Networking Linux module implements Linux-specific networking table support and the low-level data adapters required to expose kernel networking state through osquery. Its code is organized around three concerns:

- **Socket diagnostics:** Linux INET diagnostic request, response, filtering, and extension structures.
- **Firewall inspection:** A small proxy around `libiptc` for enumerating iptables chains, policies, counters, and rules.
- **Route discovery:** A netlink client that requests the kernel routing table and converts route messages into osquery rows.

The module is platform-specific. It depends on Linux networking headers, netlink and socket APIs, interface-name resolution, and the iptables connection-tracking interface exposed by `libiptc`.

## Architectural Overview

```mermaid
flowchart TD
    QueryEngine["Osquery Query Engine"] --> LinuxTables["Linux Networking Tables"]
    LinuxTables --> SocketDiag["INET Socket Diagnostics"]
    LinuxTables --> Firewall["iptables Proxy"]
    LinuxTables --> Routes["Route Table Reader"]
    SocketDiag --> KernelDiag["Linux INET Diagnostic API"]
    Firewall --> LibIptc["libiptc"]
    Routes --> Netlink["NETLINK_ROUTE"]
    Routes --> PosixUtils["POSIX Network Utilities"]
    KernelDiag --> Kernel["Linux Kernel"]
    LibIptc --> Kernel
    Netlink --> Kernel
```

The three areas are related by their role in networking inspection but are intentionally separated at the implementation level. Socket diagnostics define wire-compatible structures, the firewall proxy owns iteration and lifetime management for iptables data, and route discovery owns netlink transport, message validation, and row generation.

## Module Tree

```mermaid
flowchart LR
    Module["Osquery Tables Networking Linux"] --> Inet["inet_diag.h"]
    Module --> IptcHeader["iptc_proxy.h"]
    Module --> IptcSource["iptc_proxy.c"]
    Module --> RouteSource["routes.cpp"]
    IptcHeader --> IptcSource
    RouteSource --> NetlinkApi["Linux Netlink and rtnetlink APIs"]
    IptcSource --> IptcApi["libiptc API"]
```

## Socket Diagnostics

### Role

`osquery/tables/networking/linux/inet_diag.h` provides Linux INET diagnostic data structures and constants. It does not perform I/O itself. Instead, it defines the ABI-shaped request, response, filter, and extension records needed by code that queries TCP, DCCP, and related socket state through the kernel diagnostic interface.

### Socket Identity

The `inet_diag_sockid` structure is the common identity record embedded in diagnostic requests and responses. It contains:

- Source and destination ports in network byte order.
- Four-word source and destination address storage, allowing IPv4 and IPv6 representations.
- The interface index associated with the socket.
- A two-word socket cookie used to distinguish socket instances.
- The `INET_DIAG_NOCOOKIE` sentinel for an unavailable cookie.

The address arrays are deliberately wide enough for IPv6. Consumers must interpret them using the address family carried by the surrounding record rather than assuming an IPv4 layout.

### Diagnostic Requests

The module defines two request forms:

- `inet_diag_req` contains address-family lengths, extension flags, socket identity, state masks, and database selectors.
- `inet_diag_req_v2` adds an explicit protocol field and uses the modern diagnostic request layout.

The request extension selector supports bytecode filtering through `INET_DIAG_REQ_BYTECODE`. Bytecode instructions are represented by `inet_diag_bc_op`; each instruction describes a conditional jump and its offsets. `inet_diag_hostcond` supplies address-family, prefix-length, port, and address data for host-based conditions.

### Diagnostic Responses and Extensions

`inet_diag_msg` is the base response record. It combines socket identity with state, timer, retransmission, expiration, receive and write queue sizes, owning user ID, and inode information. The fields provide the core data traditionally associated with tools such as `netstat`.

Optional diagnostic extensions are identified by the `INET_DIAG_*` values. The structures represented in this module include:

- `inet_diag_meminfo`, which reports receive, write, forward, and total memory values.
- `tcpvegas_info`, which reports TCP Vegas enablement and round-trip timing counters.

```mermaid
flowchart TD
    Request["Diagnostic Request"] --> Identity["inet_diag_sockid"]
    Request --> StateMask["State and Protocol Filters"]
    Request --> Bytecode["Optional Bytecode Filter"]
    KernelResponse["Kernel Diagnostic Response"] --> Message["inet_diag_msg"]
    Message --> Identity
    Message --> Memory["inet_diag_meminfo Extension"]
    Message --> Vegas["tcpvegas_info Extension"]
```

## iptables Proxy

### Role

`osquery/tables/networking/linux/iptc_proxy.h` and `osquery/tables/networking/linux/iptc_proxy.c` wrap the lower-level `libiptc` API in a stable, iteration-oriented interface. The proxy presents plain structures suitable for table code while retaining the underlying library handle privately.

### Handle Lifetime

The opaque `iptcproxy_handle` owns:

- The underlying `struct iptc_handle` returned by `iptc_init`.
- Reusable storage for the current chain.
- Reusable storage for the current rule.
- The previous rule pointer required by `iptc_next_rule`.

`iptcproxy_init` allocates the wrapper and initializes the selected table, such as the filter table. If allocation or library initialization fails, it returns `NULL`. `iptcproxy_free` is null-safe, releases the underlying iptables handle when present, and then releases the wrapper.

### Chain Enumeration

`iptcproxy_first_chain` and `iptcproxy_next_chain` enumerate chains. Each returned `iptcproxy_chain` contains:

- The chain name.
- Its policy name.
- Packet and byte counters associated with the policy.

The implementation obtains policy and counters through `iptc_get_policy`. Returned chain and rule structures point into reusable storage owned by the handle, so callers should consume or copy values before advancing iteration or freeing the handle.

### Rule Enumeration

`iptcproxy_first_rule` starts iteration for a named chain, while `iptcproxy_next_rule` advances from the previously returned low-level rule. Each `iptcproxy_rule` exposes:

- The target verdict or target module name.
- Whether a match payload was detected.
- TCP or UDP source and destination port ranges when the rule carries a supported transport match.
- Source and destination addresses and masks.
- Input and output interface names and masks.
- Protocol, flags, and inversion flags.

The proxy parses TCP and UDP match data through the corresponding `ipt_tcp` or `ipt_udp` payload. Other protocols leave `match_data.valid` false. IP-level fields are copied from `struct ipt_ip`, preventing the public proxy record from depending on the lifetime of the low-level rule buffer.

### Inversion Flags

The `IPTC_INV_*` constants describe inverted rule predicates, including input interface, output interface, source address, destination address, fragmentation, and protocol. `IPTC_INV_MASK` covers all defined inversion bits. Consumers should interpret these bits together with the associated address, interface, and protocol fields.

```mermaid
sequenceDiagram
    participant Table as "Networking Table"
    participant Proxy as "iptables Proxy"
    participant Iptc as "libiptc"

    Table->>Proxy: Initialize selected table
    Proxy->>Iptc: iptc_init
    Table->>Proxy: Enumerate first chain
    Proxy->>Iptc: iptc_first_chain and iptc_get_policy
    Iptc-->>Proxy: Chain policy and counters
    Proxy-->>Table: iptcproxy_chain
    Table->>Proxy: Enumerate rules
    Proxy->>Iptc: iptc_first_rule or iptc_next_rule
    Iptc-->>Proxy: Raw ipt_entry
    Proxy-->>Table: Parsed iptcproxy_rule
    Table->>Proxy: Release handle
    Proxy->>Iptc: iptc_free
```

## Route Discovery

### Role

`osquery/tables/networking/linux/routes.cpp` reads the Linux kernel routing table using a `NETLINK_ROUTE` socket. It requests a dump of routes, validates and collects multipart netlink responses, parses route attributes, and produces osquery rows.

### Netlink Request

`genRoutes` performs the following operations:

1. Opens a datagram socket in the `NETLINK_ROUTE` protocol family.
2. Allocates a fixed maximum receive buffer of 64 KiB.
3. Builds an `RTM_GETROUTE` request with dump, request, and atomic flags.
4. Sends the request to the kernel.
5. Uses `readNetlink` to poll for responses and collect valid messages.
6. Iterates through the collected messages with `NLMSG_OK` and `NLMSG_NEXT`.
7. Converts each route message through `genNetlinkRoutes`.
8. Closes the socket and frees the buffer on every exit path.

The query context is accepted by `genRoutes` for the table interface, although route retrieval is driven by the kernel netlink request rather than query constraints in the shown implementation.

### Response Validation and Timeout Behavior

`readNetlink` protects the receive loop with a five-second maximum wait. It handles interrupted polling, rejects unrecoverable receive failures, checks netlink message validity, ignores messages with mismatched sequence or process identifiers, and stops on `NLMSG_DONE`. Multipart responses continue while `NLM_F_MULTI` is set.

When a malformed or error message follows already collected data, the function can return success for processing the valid prefix. When no usable data has been received, it returns an error status. These behaviors allow the table to preserve valid kernel output without treating every later protocol condition as a total query failure.

### Address and Default Route Handling

`getNetlinkIP` converts route attributes with `inet_ntop` and trims the resulting string. It supports IPv4 and IPv6 families and logs unsupported families. `getDefaultRouteIP` supplies `0.0.0.0` for IPv4 and `::` for IPv6 when a route message has no explicit destination attribute.

The destination prefix length becomes the CIDR-style `netmask` value. Full-length prefixes are represented by their address family default behavior, while non-full-length prefixes are retained from `rtm_dst_len`.

### Route Row Construction

`genNetlinkRoutes` maps kernel attributes to row fields as follows:

| Kernel information | Row field | Description |
| --- | --- | --- |
| `RTA_OIF` | `interface` | Interface name resolved from the numeric index. |
| `RTA_GATEWAY` | `gateway` | Next-hop address. |
| `RTA_PREFSRC` | `source` | Preferred source address. |
| `RTA_DST` | `destination` | Destination network or host address. |
| `RTA_PRIORITY` | `metric` | Route priority, defaulting to zero. |
| `RTAX_MTU` | `mtu` | Nested route metric for maximum transmission unit. |
| `RTAX_HOPLIMIT` | `hopcount` | Nested route metric for hop limit. |
| `rtm_type` | `type` | `gateway`, `local`, `broadcast`, `anycast`, or `other`. |
| `rtm_flags` | `flags` | Kernel route flags. |
| `rtm_dst_len` | `netmask` | Prefix length in CIDR form. |

The implementation initializes `metric`, `hopcount`, and `mtu` before parsing attributes. If no destination is supplied, it synthesizes the family-specific default route address. Route types not explicitly recognized are grouped under `other`.

```mermaid
flowchart TD
    Start["Start Route Query"] --> Open["Open NETLINK_ROUTE Socket"]
    Open --> Request["Send RTM_GETROUTE Dump"]
    Request --> Poll["Poll With Five Second Limit"]
    Poll --> Validate["Validate Netlink Header"]
    Validate --> Match["Match Sequence and Process ID"]
    Match --> Attributes["Parse Route Attributes"]
    Attributes --> Row["Build Osquery Row"]
    Row --> More{{"More Messages?"}}
    More -->|"yes"| Poll
    More -->|"no"| Close["Close Socket and Return Rows"]
```

## Component Responsibilities

| Source file | Responsibility | Primary component families |
| --- | --- | --- |
| `osquery/tables/networking/linux/inet_diag.h` | Defines Linux INET diagnostic ABI records, filters, and extensions. | `inet_diag_sockid`, request and response records, bytecode and extension structures. |
| `osquery/tables/networking/linux/iptc_proxy.h` | Declares the opaque iptables proxy and normalized chain and rule records. | `iptcproxy_handle`, `iptcproxy_chain`, `iptcproxy_rule`, inversion constants. |
| `osquery/tables/networking/linux/iptc_proxy.c` | Implements iptables handle lifetime, chain iteration, rule iteration, and payload parsing. | `iptc_handle`, `ipt_entry`, `ipt_ip`, `ipt_tcp`, `ipt_udp`, `xt_entry_match`, counters. |
| `osquery/tables/networking/linux/routes.cpp` | Queries and parses Linux route state through netlink. | `nlmsghdr`, route attributes, netlink helpers, route row generation. |

## Operational Considerations

- **Privileges:** Visibility into socket diagnostics, iptables state, and routes depends on the privileges and kernel policy of the osquery process.
- **Linux ABI compatibility:** The diagnostic and iptables structures mirror Linux and netfilter interfaces. Changes in kernel headers or library ABI should be evaluated when updating build environments.
- **Pointer ownership:** Chain and rule results are backed by reusable proxy storage. Callers should copy values they need after each iteration step.
- **Address families:** IPv4 and IPv6 are handled explicitly in route conversion and represented through family-aware address storage in socket diagnostics.
- **Failure handling:** Socket creation, memory allocation, send, receive, timeout, and malformed-message failures return empty or error results rather than emitting partially initialized rows.
- **Buffer limits:** Route collection uses a 64 KiB netlink buffer. Very large responses are bounded by this allocation and the validation logic in `readNetlink`.

## Summary

Osquery Tables Networking Linux is a platform adapter layer for Linux networking inspection. Its INET diagnostic definitions model kernel socket diagnostics, its iptables proxy converts `libiptc` iteration into stable chain and rule records, and its route reader transforms netlink route messages into query rows. Together, these components provide the low-level structures and transport logic required for Linux networking tables while keeping kernel-specific details isolated from higher-level table consumers.
