# DNS Resolvers

The DNS Resolvers sub-module implements the POSIX `dns_resolvers` table generator. It reads the default resolver state populated by libresolv and converts nameservers, sort-list entries, and search domains into osquery rows.

## Responsibilities

- Call `res_init` before reading the resolver library's global `_res` state.
- Emit `nameserver`, `sortlist`, and `search` rows from `__res_state`.
- Format socket addresses through the shared POSIX networking utilities.
- Dispatch namespace-constrained queries through `generateInNamespace`.
- Close resolver state with `res_close` before returning.

## Row Construction

| Type | Source | Key fields |
| --- | --- | --- |
| `nameserver` | `_res.nsaddr_list` | `id`, numeric `address`, `netmask` `32`, `options` |
| `sortlist` | `_res.sort_list` | `id`, numeric `address`, configured `netmask`, `options` |
| `search` | `_res.dnsrch` | `id`, search-domain `address`, `options` |

The index is zero-based within each row category. All rows set `pid_with_namespace` to `0` in the default implementation. Resolver initialization failure returns an empty result; empty resolver categories are normal and produce no rows.

## Control Flow

```mermaid
flowchart TD
    Entry["genDNSResolvers"] --> Constraint{{"Namespace constraint?"}}
    Constraint -->|"Yes"| Namespace["generateInNamespace"]
    Constraint -->|"No"| Direct["genDNSResolversImpl"]
    Namespace --> Init["res_init"]
    Direct --> Init
    Init --> State["Read __res_state"]
    State --> Rows["Build resolver rows"]
    Rows --> Close["res_close"]
    Close --> Result["Return QueryData"]
```

## Components and Dependencies

The central native component is `osquery.osquery.tables.networking.posix.dns_resolvers::__res_state`, the resolver-library state object represented by `_res`. The generator also uses osquery table/query types, namespace table-container IPC, logging support, and the POSIX `ipAsString` utility.

The module is read-only and does not perform DNS lookups, modify resolver configuration, or directly parse resolver configuration files. It provides a point-in-time view of the resolver state visible in the selected execution namespace.

## Source

[Source file](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/posix/dns_resolvers.cpp)
