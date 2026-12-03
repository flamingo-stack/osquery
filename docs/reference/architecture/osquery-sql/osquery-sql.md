# Osquery Sql

The Osquery Sql module is the SQLite-backed execution layer for osquery. It turns SQL statements into typed query results, exposes osquery table plugins as SQLite virtual tables, registers osquery-specific scalar functions, and applies safety controls to in-memory SQLite connections. The module is implemented in C++ and is shared by the shell, daemon, extensions, scheduled queries, and other higher-level SQL consumers.

## Purpose and Scope

The module provides five closely related capabilities:

- Managed SQLite connections with RAII lifetime, contention handling, memory settings, and table attachment.
- Query execution, result conversion, column introspection, table discovery, and query-plan type inference.
- A registry-backed SQLite plugin that exposes SQL operations through the internal `sql` registry.
- A virtual-table bridge between SQLite's cursor callbacks and osquery `TablePlugin` implementations.
- Built-in SQL functions for string handling, regular expressions, networking, hashing, encoding, filesystem operations, versioning, and other osquery operations.

The current module has no recorded upstream or downstream artifacts in the repository ecosystem snapshot. Its runtime behavior is therefore best understood as an internal integration point between SQLite and osquery's table, registry, flag, and query-result abstractions.

The detailed documentation is split into [SQLite Execution](sqlite_execution/sqlite_execution.md) and [Virtual Table Integration](virtual_table_integration/virtual_table_integration.md), which together cover every source file represented in this module.

## Architecture Overview

The module creates optimized in-memory SQLite databases. Each connection receives the registered SQL functions and virtual tables exposed by the osquery table registry. SQL execution then flows through SQLite's prepare and step APIs, while virtual-table callbacks route scans and updates back to table plugins.

```mermaid
flowchart LR
    Caller["Shell, daemon, scheduler, or extension"] --> SQLPlugin["SQLite SQL plugin"]
    SQLPlugin --> DBManager["SQLite DB manager"]
    DBManager --> Connection["Managed or transient SQLite connection"]
    Connection --> Authorizer["SQLite authorizer"]
    Connection --> Functions["Osquery SQL functions"]
    Connection --> VirtualTables["Attached virtual tables"]
    VirtualTables --> Registry["Table registry"]
    Registry --> TablePlugin["Table plugin or extension"]
    TablePlugin --> Rows["Generated rows or row generator"]
    Connection --> Results["Typed query results"]
```

## Module Components

### SQLite Execution and Resource Management

The [SQLite Execution](sqlite_execution/sqlite_execution.md) sub-module documents `sqlite_util.h`, `sqlite_util.cpp`, and the string-function implementation in `sqlite_string.cpp`. It covers connection ownership, query execution, authorizer policy, query planning, column inference, typed result handling, and built-in string SQL functions.

### Virtual Table Integration

The [Virtual Table Integration](virtual_table_integration/virtual_table_integration.md) sub-module documents `virtual_table.h` and `virtual_table.cpp`. It explains how table schemas are obtained from the registry, how SQLite virtual-table callbacks become table-plugin requests, and how constraints, required columns, indexes, aliases, generators, event attributes, and extension writes are handled.

## End-to-End Query Flow

A normal query begins with `SQLiteSQLPlugin::query` or `SQLInternal`. The manager returns a configured database instance, optionally enables the warm table cache, and executes one or more SQL statements. SQLite invokes virtual-table planning and filtering callbacks as needed. The resulting SQLite values are converted into `QueryDataTyped`; legacy callers can receive converted `QueryData` rows.

```mermaid
sequenceDiagram
    participant Client as "SQL caller"
    participant Plugin as "SQLite SQL plugin"
    participant Manager as "SQLite DB manager"
    participant SQLite as "SQLite connection"
    participant VTable as "Virtual table"
    participant Table as "Table plugin"

    Client->>Plugin: Execute SQL query
    Plugin->>Manager: Request managed connection
    Manager->>SQLite: Return configured in-memory database
    Plugin->>SQLite: Prepare statement
    SQLite->>VTable: Plan constraints and requested columns
    VTable->>Table: Generate rows with QueryContext
    Table-->>VTable: Return rows or generator
    VTable-->>SQLite: Expose cursor values
    SQLite-->>Plugin: Return result rows
    Plugin->>Manager: Clear affected-table state
    Plugin-->>Client: Return typed or legacy results
```

## Connection Lifecycle

`SQLiteDBManager` owns a primary in-memory SQLite database and a managed `SQLiteDBInstance` wrapper. `get()` attempts to share the primary database when its mutex is available. If another caller owns the primary connection, the manager opens a transient optimized database instead. `getUnique()` always creates a transient connection, which is useful for isolation and tests.

Each optimized connection receives memory-oriented settings such as disabled journaling and synchronous I/O, then receives version, math, string, operation, filesystem, hashing, encoding, and network extensions. Virtual tables are attached after initialization. `resetPrimary()` releases the primary connection and causes the next request to rebuild it.

The connection wrapper tracks tables affected by the current query, whether cache use was requested, and the lock required for schema attachment and callback access. At the end of a query, affected-table constraints, cache data, and used-column information are cleared so state cannot leak into the next statement.

## Safety and Policy Controls

The SQLite authorizer uses an allowlist rather than permitting SQLite actions by default. It allows normal reads and selects, controlled table and view creation, virtual-table operations, SQL functions, recursive queries, and transactions. `SQLITE_ATTACH` is deliberately excluded because attaching arbitrary files could permit unintended writes.

Only a small set of pragmas is accepted: `table_info`, `table_xinfo`, `function_list`, `journal_mode`, `case_sensitive_like`, and `collation_list`. The manager also configures a low SQLite soft heap limit and uses in-memory database settings.

Table availability is controlled by the `disable_tables` and `enable_tables` flags. A disabled table is not attached to a connection. The virtual-table implementation also applies table-specific requirements, user-context checks, event enablement checks, and exception behavior.

## Query Results and Type Inference

The execution layer reads SQLite rows using column names and SQLite runtime types. Integer values become signed 64-bit values, floating-point values become doubles, nulls use the configured `nullvalue` string, and other values are conveyed as strings. Typed results can be escaped with `SQLInternal::escapeResults`, and `getSize` estimates the memory occupied by column names and values.

Column introspection first asks SQLite for declared column types. Expressions and subqueries often have no declared type, so `QueryPlanner` runs `EXPLAIN QUERY PLAN` and `EXPLAIN`, then maps SQLite opcodes such as arithmetic, comparisons, casts, concatenation, and aggregates to osquery column types. The planner also identifies scanned tables for callers that need dependency information.

## SQL Extensions

The string extension implementation registers the following deterministic SQLite functions:

| Function | Behavior |
| --- | --- |
| `split(value, tokens, index)` | Splits using token characters and returns the selected element. |
| `regex_split(value, expression, index)` | Splits using a regular expression and returns the selected element. |
| `regex_match(value, expression, index)` | Returns a selected regular-expression match or null. |
| `concat(value, ...)` | Concatenates non-null arguments. |
| `concat_ws(separator, value, ...)` | Concatenates non-null arguments with a separator. |
| `inet_aton(address)` | Converts a valid IPv4 address to a decimal integer; IPv6 and invalid input return null. |

Null arguments generally produce null for split and match operations. Empty split tokens and malformed or oversized regular expressions produce SQLite errors. Regular-expression input is bounded by the hidden `regex_max_size` flag, whose default is 256 bytes. Other extension families are registered by the execution layer but are implemented outside the files covered here.

## Virtual Table Contract

Every registered table is represented as a SQLite virtual table. During creation, the bridge asks the table registry for column metadata, constructs a `CREATE TABLE` declaration, records column types and options, and creates aliases or views when requested. Table attributes are retained in `VirtualTableContent` so query execution can detect event-based and user-based behavior.

SQLite calls `xBestIndex` to offer constraints and used-column information. The bridge marks indexed and required columns as candidates for optimized access, records a constraint set, and supplies an estimated cost. `xFilter` converts SQLite constraint values into an osquery `QueryContext`, invokes either a local table plugin or an extension through the registry, and exposes generated rows through `xColumn`, `xNext`, `xEof`, and `xRowid`.

Extension tables may support writes. `xUpdate` translates insert, update, and delete operations into registry requests, serializes typed values as JSON, validates status responses, and returns SQLite read-only, constraint, or generic errors as appropriate.

## Configuration and Diagnostics

The following flags influence module behavior:

- `disable_tables` and `enable_tables` select which tables are attached.
- `nullvalue` controls the string emitted for SQL null values.
- `table_delay` inserts a delay between repeated scans of the same table.
- `extensions_default_index` gives extension-table columns default index behavior.
- `ignore_table_exceptions` controls whether table exceptions are converted to SQLite errors or rethrown.
- `planner` enables diagnostic output for cursor creation, constraint planning, filtering, and row counts.
- `enable_foreign` enables no-op foreign virtual tables where supported.

When required constraints, user permissions, or event conditions are not satisfied, the bridge logs warnings and may return a constraint error. Shell users are directed to the corresponding osquery schema documentation by the runtime implementation.

## Related Source Files

The implementation covered by this module is located in:

- [`sqlite_string.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/sql/sqlite_string.cpp)
- [`sqlite_util.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/sql/sqlite_util.h)
- [`sqlite_util.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/sql/sqlite_util.cpp)
- [`virtual_table.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/sql/virtual_table.h)
- [`virtual_table.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/sql/virtual_table.cpp)

## Component Inventory

The core symbols represented by this module are:

- String SQL support: `sockaddr` and `sockaddr_in` in `sqlite_string.cpp`.
- Query planning: `Opcode` in `sqlite_util.h`.
- SQL registration and typed-result escaping: `SQLiteSQLPlugin` and `StringEscaperVisitor` in `sqlite_util.cpp`.
- SQLite virtual-table ABI and cursor state: `sqlite3_module`, `BaseCursor`, and `VirtualTable` across the virtual-table implementation and header.

Together, these components form the execution boundary between SQL text, SQLite's virtual-table engine, osquery's table registry, and the typed result structures consumed by the rest of osquery.
