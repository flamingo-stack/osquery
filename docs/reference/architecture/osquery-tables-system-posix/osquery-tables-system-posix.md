# Osquery Tables System Posix

The Osquery Tables System Posix module implements portable POSIX-oriented system tables and supporting utilities. It exposes login and historical session records, shell command history, process resource limits, and certificate metadata helpers to the broader osquery table layer.

The module is implemented in five source files. Four files provide table-generation paths, while `openssl_utils.cpp` provides shared X.509 extraction and normalization helpers used by certificate-oriented tables. The implementations rely on operating-system interfaces such as `utmpx`, `getrlimit`, filesystem traversal, and OpenSSL X.509 APIs.

## Scope And Responsibilities

The module has four functional areas:

- [Session Records](session_records/session_records.md) reads current and historical `utmpx` records and converts them into query rows.
- [Shell History](shell_history/shell_history.md) discovers per-user history files, parses Bash and Z shell timestamp formats, and yields command rows incrementally.
- [Certificate Utilities](certificate_utilities/certificate_utilities.md) translates OpenSSL certificate fields into stable strings, timestamps, and security attributes.
- [Resource Limits](resource_limits/resource_limits.md) enumerates supported POSIX resource limits and reports soft and hard values.

## Architecture Overview

The table generators are thin adapters around platform APIs. They translate native structures into osquery `QueryData`, `Row`, or streamed `DynamicTableRowHolder` values. Shared osquery facilities provide query context, user enumeration, filesystem access, and logging.

```mermaid
flowchart LR
    QueryEngine["Osquery Query Engine"] --> TableGenerators["POSIX Table Generators"]
    TableGenerators --> SessionAPI["utmpx Session APIs"]
    TableGenerators --> HistoryFS["User Home History Files"]
    TableGenerators --> ResourceAPI["getrlimit Resource API"]
    CertificateTable["Certificate Table"] --> CertificateUtils["OpenSSL Certificate Utilities"]
    CertificateUtils --> OpenSSL["OpenSSL X.509 APIs"]
    SessionAPI --> SessionRows["Session Rows"]
    HistoryFS --> HistoryRows["History Rows"]
    ResourceAPI --> LimitRows["Limit Rows"]
    CertificateUtils --> CertificateRows["Certificate Attributes"]
```

## Component Relationships

```mermaid
flowchart TD
    Context["Query Context"] --> Users["User Enumeration"]
    Users --> ShellHistory["Shell History Generator"]
    ShellHistory --> FileReader["Filesystem Reader"]
    FileReader --> HistoryRows["Command Rows"]
    Context --> LoggedUsers["Logged In Users Generator"]
    Context --> LastAccess["Last Access Generator"]
    LoggedUsers --> Utmpx["Current utmpx Entries"]
    LastAccess --> Wtmpx["Historical utmpx Entries"]
    Utmpx --> SessionRows["Login Rows"]
    Wtmpx --> SessionRows
    LimitGenerator["Ulimit Info Generator"] --> Rlimit["POSIX rlimit Values"]
    Rlimit --> LimitRows["Resource Limit Rows"]
    CertificateConsumer["Certificate Consumer"] --> CertificateHelpers["Certificate Helpers"]
    CertificateHelpers --> X509["X509 Certificate Object"]
```

## Data Flow

A query invokes a generator with a `QueryContext`. Session and resource-limit generators collect rows in memory and return `QueryData`. Shell history uses a row-yield callback so large history files can be processed without requiring one aggregate result container. Certificate helpers return optional values when OpenSSL cannot provide or convert an attribute.

```mermaid
sequenceDiagram
    participant Query as "Query Engine"
    participant Generator as "Table Generator"
    participant Native as "POSIX or OpenSSL API"
    participant Rows as "Query Rows"

    Query->>Generator: Invoke table generation
    Generator->>Native: Enumerate or inspect native data
    Native-->>Generator: Native records or attributes
    Generator->>Generator: Normalize fields and handle failures
    Generator-->>Rows: Append or yield normalized row
    Rows-->>Query: Return table result
```

## Portability And Error Handling

Platform differences are isolated with conditional compilation and API-specific branches. The historical login implementation uses the macOS WTMPX functions where available and the standard `utmpx` enumeration elsewhere. The current-login implementation excludes the system process with PID 1 and adapts login type names for FreeBSD differences.

Failed individual operations generally do not abort the complete table scan:

- A failed resource-limit lookup is logged and the remaining limits are attempted.
- A missing or unreadable shell history file contributes no rows.
- Missing or malformed certificate attributes return an empty optional value.
- Unknown `utmpx` types are represented as an empty or `unknown` type name depending on the table path.

## Native Interfaces And Row Semantics

| Area | Native source | Main normalized fields |
| --- | --- | --- |
| Historical sessions | `utmpx` WTMPX database | `username`, `tty`, `pid`, `type`, `type_name`, `time`, `host` |
| Current sessions | `utmpx` UTMPX database | `user`, `tty`, `host`, `time`, `pid`, `type` |
| Shell history | User home files and macOS Bash session files | `uid`, `history_file`, `time`, `command` |
| Resource limits | `getrlimit` and `struct rlimit` | `type`, `soft_limit`, `hard_limit` |
| Certificate metadata | OpenSSL `X509` | Digest, identity, key, validity, and usage attributes |

## Operational Considerations

The session tables depend on operating-system accounting files and therefore reflect what the host records, not necessarily every authentication event. Shell history is user-controlled data: files may be absent, truncated, encoded unexpectedly, or configured with formats not recognized by the parser. Certificate values depend on the capabilities and version of the linked OpenSSL implementation.

Queries over shell history can read many files across user directories. Callers should constrain collection frequency and scope where appropriate. Resource-limit values describe the process executing the query and may differ from limits applied to another service or login session.

## Maintenance Guidance

When extending this module:

1. Preserve the established osquery row names and value conventions.
2. Keep platform-specific APIs behind conditional compilation or dedicated helper branches.
3. Treat malformed native data as a per-record failure where possible.
4. Use the existing filesystem and query-context abstractions instead of duplicating traversal logic.
5. Add coverage for timestamp parsing, unknown native enum values, unavailable limits, and missing certificate fields.

## Source Components

The module's core components are `utmpx` in [`last.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/posix/last.cpp) and [`logged_in_users.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/posix/logged_in_users.cpp), `tm` in [`openssl_utils.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/posix/openssl_utils.cpp), `HistoryState` in [`shell_history.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/posix/shell_history.cpp), and `rlimit` in [`ulimit_info.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/posix/ulimit_info.cpp). These components are implementation details rather than public API contracts; the observable contract is the table schema and its normalized output.
