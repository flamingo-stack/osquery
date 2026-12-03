# Dns Resolvers

The Dns Resolvers module implements the POSIX `dns_resolvers` table generator. It reads the resolver state maintained by the platform resolver library and exposes configured nameservers, resolver sort-list entries, and DNS search domains as osquery rows. The generator also supports namespace-aware execution when the query includes a namespace constraint.

The implementation is contained in [`osquery/tables/networking/posix/dns_resolvers.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/posix/dns_resolvers.cpp).

## Purpose And Scope

Dns Resolvers is a read-only networking table implementation for POSIX platforms. Its responsibilities are to:

- Initialize the resolver library before reading resolver state.
- Read the process-visible default resolver configuration from the resolver library's global state.
- Convert configured nameserver and sort-list addresses to strings.
- Emit resolver options and the appropriate row type for each configuration entry.
- Preserve DNS search-list values as configured.
- Run the generator inside a requested network namespace when namespace constraints are present.
- Release resolver-library resources before returning results.

The module does not perform DNS lookups, contact nameservers, change resolver configuration, or manage resolver configuration files directly.

## Position In The System

Dns Resolvers is a child module of the POSIX networking table area. It depends on common osquery table types and query context handling, the POSIX networking address formatter, resolver-library APIs, and the namespace table-container mechanism.

```mermaid
flowchart LR
    QueryEngine["osquery Query Engine"] --> TableGenerator["Dns Resolvers Generator"]
    TableGenerator --> QueryContext["Query Context"]
    TableGenerator --> ResolverLibrary["POSIX Resolver Library"]
    TableGenerator --> AddressUtility["POSIX Address Utility"]
    TableGenerator --> NamespaceIPC["Namespace Table Container IPC"]
    TableGenerator --> QueryData["Query Data Rows"]
```

The resolver library supplies the source state. The address utility supplies string conversion for socket addresses. The namespace IPC path changes where the generator executes; it does not change the row construction logic.

## Core Components

The module exposes one indexed generator function:

| Component | Role |
| --- | --- |
| `osquery::tables::genDNSResolvers` | Public table-generation entry point. Selects normal or namespace-aware execution based on the query context. |
| `genDNSResolversImpl` | Internal implementation that initializes the resolver library, reads `_res`, builds rows, closes resolver state, and returns `QueryData`. |
| `struct __res_state` | Resolver-library state object represented by the `_res` global. It supplies nameservers, sort-list entries, search domains, and resolver options. |
| `ipAsString` | POSIX networking utility used to render socket addresses as strings. |

The `__res_state` entry is a resolver-library data structure rather than an osquery-owned class. Its fields are treated as the platform resolver API exposes them through `resolv.h`.

## Architecture Overview

```mermaid
flowchart TD
    Entry["genDNSResolvers"] --> NamespaceCheck["Check Namespace Constraint"]
    NamespaceCheck -->|"Constraint Present"| Namespaced["generateInNamespace"]
    NamespaceCheck -->|"No Constraint"| Direct["genDNSResolversImpl"]
    Namespaced --> Implementation["Resolver Implementation"]
    Direct --> Implementation
    Implementation --> Init["res_init"]
    Init --> State["Global _res State"]
    State --> Nameservers["Nameserver Entries"]
    State --> SortList["Sort-list Entries"]
    State --> SearchList["Search Domains"]
    Nameservers --> Rows["QueryData"]
    SortList --> Rows
    SearchList --> Rows
    Rows --> Close["res_close"]
```

## Resolver State Acquisition

The internal implementation follows a fixed lifecycle:

1. It creates an empty `QueryData` result collection.
2. It calls `res_init()` to ask the resolver library to populate its default resolver state.
3. If initialization returns `-1`, it returns an empty result immediately.
4. It binds a reference to the resolver library's `_res` object, represented as `struct __res_state`.
5. It reads nameservers, sort-list entries, and search domains from that state.
6. It calls `res_close()` after row generation.
7. It returns all generated rows.

No row is emitted before successful resolver initialization. The module therefore reports an empty table for resolver initialization failure rather than manufacturing partial or fallback data.

## Row Generation

Every emitted row contains the common osquery resolver-table fields that the implementation populates:

| Column | Nameserver Rows | Sort-list Rows | Search Rows |
| --- | --- | --- | --- |
| `id` | Zero-based nameserver index | Zero-based sort-list index | Zero-based search-list index |
| `type` | `nameserver` | `sortlist` | `search` |
| `address` | Address formatted from `_res.nsaddr_list[i]` | Address formatted from `_res.sort_list[i].addr` | Search-domain string from `_res.dnsrch[i]` |
| `netmask` | String value `32` | Sort-list mask from `_res.sort_list[i].mask` | Not populated by this implementation |
| `options` | `_res.options` | `_res.options` | `_res.options` |
| `pid_with_namespace` | String value `0` | String value `0` | String value `0` |

The table can contain multiple row types in one result. The `id` value is scoped to the entry category because each category has its own loop and index sequence; it is not a globally unique identifier across the entire result set.

### Nameserver Rows

When `_res.nscount` is greater than zero, the implementation iterates through `_res.nsaddr_list`. Each socket address is passed to `ipAsString`, and the resulting address is stored in `address`. Nameserver rows use the literal type `nameserver` and a netmask value of `32`.

### Sort-List Rows

When `_res.nsort` is greater than zero, the implementation iterates through `_res.sort_list`. It formats each entry's address and copies the entry's mask to `netmask`. Sort-list rows use the literal type `sortlist`.

### Search Rows

The implementation checks each slot from zero through `MAXDNSRCH - 1`. A non-null `_res.dnsrch[i]` pointer produces a row whose `address` field contains the search-domain string. Search rows use the literal type `search`; they do not populate `netmask`.

## Data Flow

```mermaid
sequenceDiagram
    participant Caller as Query Caller
    participant Generator as Dns Resolvers Generator
    participant Resolver as Resolver Library
    participant Formatter as Address Formatter
    participant Results as Query Data

    Caller->>Generator: Request dns_resolvers rows
    Generator->>Generator: Inspect namespace constraint
    Generator->>Resolver: res_init()
    Resolver-->>Generator: Populate global _res state
    Generator->>Resolver: Read nameservers, sort list, and search list
    Generator->>Formatter: Convert socket addresses
    Formatter-->>Generator: Return address strings
    Generator->>Results: Append typed resolver rows
    Generator->>Resolver: res_close()
    Generator-->>Caller: Return QueryData
```

## Namespace-Aware Execution

`genDNSResolvers` checks the `QueryContext` with `hasNamespaceConstraint(context)`.

- If no namespace constraint exists, it constructs a `GLOGLogger` and calls `genDNSResolversImpl` directly.
- If a namespace constraint exists, it calls `generateInNamespace(context, "dns_resolvers", genDNSResolversImpl)`.

The namespace-aware branch allows resolver state to be collected in the requested namespace. The table name passed to the namespace mechanism is `dns_resolvers`, and the same implementation function is used after the execution context has been selected.

```mermaid
flowchart TD
    Request["Table Request"] --> Constraint{"Namespace Constraint?"}
    Constraint -->|"No"| Local["Run In Current Context"]
    Constraint -->|"Yes"| Target["Run In Requested Namespace"]
    Local --> Read["Read Resolver State"]
    Target --> Read
    Read --> Emit["Emit dns_resolvers Rows"]
```

## Error And Empty-State Behavior

The implementation has one explicit initialization failure path:

- If `res_init()` returns `-1`, the function returns an empty `QueryData` result.

Other empty-state cases are normal configuration states rather than errors:

- `nscount` equal to zero produces no `nameserver` rows.
- `nsort` equal to zero produces no `sortlist` rows.
- Null search-list slots produce no `search` rows.
- A resolver state may therefore produce no rows or only one of the supported row categories.

The source does not add logging or error rows for failed initialization. The `Logger` parameter is part of the internal generator signature, but this implementation does not use it directly.

## Resource And Concurrency Considerations

The resolver state is accessed through the resolver library's global `_res` object. This means the implementation is intentionally tied to the process-visible default resolver state rather than an independently created resolver context. `res_init()` and `res_close()` bracket each collection operation.

Because the module reads global resolver state, callers should treat the result as a snapshot of the resolver configuration available to the execution context at collection time. It is not a persistent cache and does not guarantee that configuration remains unchanged after the query completes.

The namespace branch is significant on systems where resolver configuration differs by network namespace. It ensures that the resolver-library state is inspected in the namespace selected by the query mechanism rather than always in the caller's original namespace.

## Platform And Portability Notes

The source is under the POSIX networking table tree and includes `<netinet/in.h>` and `<resolv.h>`. Its behavior therefore depends on the platform's resolver-library ABI and the availability of the fields used from `struct __res_state`.

Important portability characteristics include:

- Nameserver addresses are read from `_res.nsaddr_list` and formatted through the shared POSIX networking utility.
- Sort-list addresses and masks are read from `_res.sort_list`.
- Search-list capacity is bounded by the platform-provided `MAXDNSRCH` constant.
- Resolver options are copied from `_res.options` into every emitted row.
- Namespace-aware collection is available only when the surrounding osquery namespace infrastructure supports the requested constraint.

## Configuration And Query Semantics

Dns Resolvers has no module-specific configuration file, command-line flag, or writable setting in this implementation. Its output is determined by the resolver state initialized by the host platform and by the namespace constraint, if any, supplied in the query context.

A conceptual query result may contain rows shaped like the following. The values are illustrative and describe column types rather than a guaranteed host configuration.

```text
id | type       | address       | netmask | options | pid_with_namespace
0  | nameserver | 192.0.2.53    | 32      | 0       | 0
0  | sortlist   | 192.0.2.0     | 24      | 0       | 0
0  | search     | example.test  |         | 0       | 0
```

## Maintenance Guidance

Changes to this module should preserve the following invariants:

- Keep resolver initialization and cleanup paired, including paths that return no rows.
- Keep the row `type` values stable because consumers use them to distinguish nameservers, sort-list entries, and search domains.
- Preserve the distinction between category-local indexes and globally unique identifiers.
- Use the shared address formatter for socket-address conversion rather than duplicating address-formatting logic.
- Retain namespace-aware dispatch so queries constrained to a namespace inspect the correct resolver context.
- Treat platform resolver structures as compatibility-sensitive interfaces and verify field availability before changing the supported platform matrix.

## Summary

Dns Resolvers is a compact adapter between the POSIX resolver library and osquery's table framework. It initializes the host resolver state, translates three resolver configuration categories into typed rows, supports namespace-specific execution, and closes the resolver state after collection. Its output is a point-in-time view of the default resolver configuration visible to the selected execution context.
