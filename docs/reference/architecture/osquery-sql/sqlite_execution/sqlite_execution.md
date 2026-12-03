# SQLite Execution

The SQLite Execution sub-module owns osquery's SQLite connection abstraction, query execution path, result conversion, query planning, authorization policy, and string-oriented SQL extensions. It is the implementation behind the internal `sql` registry plugin and the `SQLInternal` convenience object.

## Responsibilities

- Create optimized in-memory SQLite databases.
- Reuse a primary connection when contention permits and create transient connections otherwise.
- Attach registered virtual tables and deterministic SQL functions.
- Execute multiple SQL statements safely and collect typed rows.
- Introspect result columns and infer types for expressions with SQLite bytecode.
- Enforce an allowlist of SQLite actions and pragmas.
- Track affected virtual tables so per-query constraints and caches are reset.
- Provide string splitting, regular-expression, concatenation, and IPv4 conversion functions.

## Main Components

### `SQLiteDBInstance`

`SQLiteDBInstance` is an RAII wrapper around an `sqlite3` pointer. It records whether the instance owns the managed primary connection, holds the connection lock when possible, exposes attachment locking, and tracks affected tables. A transient instance opens and closes its own optimized database.

The instance also carries per-query cache state. Virtual-table callbacks use `addAffectedTable`, `tableCalled`, `useCache`, and `clearAffectedTables` to coordinate constraints, selected columns, cache contents, and event attributes.

### `SQLiteDBManager`

`SQLiteDBManager` is the only supported resource manager for internal SQLite access. Its singleton stores the primary database, the primary connection wrapper, creation and access mutexes, and enabled or disabled table sets. `get()` returns a managed or transient connection; `getUnique()` always creates a new connection; `resetPrimary()` releases the primary database.

The manager initializes the SQLite soft heap limit and reads table-selection flags. Before a connection is returned, it receives registered virtual tables. The caller must initialize osquery before requesting a connection so the table registry is populated.

### `SQLiteSQLPlugin`

The internal `sql` registry plugin exposes four operations:

- `query` executes a statement and returns `QueryData`.
- `getQueryColumns` returns result column names and inferred types.
- `getQueryTables` uses `QueryPlanner` to identify scanned tables.
- `attach` and `detach` add or remove a table on the primary connection.

The plugin clears affected-table state after query execution. Attach and detach deliberately use the primary connection because registry operations mutate shared schema state.

### `SQLInternal`

`SQLInternal` bypasses the registry call path for internal callers. Its constructor executes a query and stores `QueryDataTyped`, status, and whether any affected table is event-based. `escapeResults` removes or transforms non-printable bytes in string values. `getSize` estimates result memory usage.

## Query Execution

`queryInternal` accepts a query string and a connection. It repeatedly prepares statements until the input is exhausted, allowing multiple statements separated by whitespace or semicolons. Each prepared statement is passed to `readRows`, which steps through rows, records column names, converts SQLite values, finalizes the statement, and returns a `Status` on failure.

The connection's attachment lock is held while SQLite prepares and executes each statement. SQLite memory is released after the statement loop. Errors are reported using SQLite's message and are not silently converted into successful empty results.

```mermaid
flowchart TD
    Start["SQL text"] --> Prepare["Prepare next statement"]
    Prepare --> Check["SQLite authorizer checks action"]
    Check --> Step["Step prepared statement"]
    Step --> Row["Convert columns into typed row"]
    Row --> More{{"More rows?"}}
    More -->|"yes"| Step
    More -->|"no"| Next{{"More statements?"}}
    Next -->|"yes"| Prepare
    Next -->|"no"| Done["Finalize and return status"]
```

## Authorization Policy

`sqliteAuthorizer` permits only selected SQLite operations. Reads, selects, SQL functions, recursive queries, transactions, virtual-table creation and removal, and controlled table or view operations are allowed. Every other action is denied. Pragmas are checked separately against a small allowlist.

This policy is important because osquery executes SQL against a process-local database abstraction rather than an arbitrary user-selected database. In particular, `SQLITE_ATTACH` is not allowed.

## Type Inference

`getQueryColumnsInternal` first prepares the statement and asks SQLite for each output column's name and declared type. A column expression can have no declared type, so the function creates a `QueryPlanner` when any type is `UNKNOWN`.

`QueryPlanner` executes `EXPLAIN QUERY PLAN` to collect scanned table names and `EXPLAIN` to collect virtual-machine instructions. `applyTypes` tracks registers through copies, casts, arithmetic, comparisons, concatenation, and aggregate operations. The `Opcode` component maps a SQLite register (`P1`, `P2`, or `P3`) to an osquery `ColumnType`.

The planner is intentionally limited: it is a type-inference helper, not a replacement query optimizer. It should be run only when the normal declared-type path cannot determine all output types.

## String SQL Functions

`registerStringExtensions` installs six deterministic functions:

| Function | Inputs | Result behavior |
| --- | --- | --- |
| `split` | value, token set, index | Splits on token characters and returns the selected element. |
| `regex_split` | value, regular expression, index | Splits on a bounded regular expression. |
| `regex_match` | value, regular expression, index | Returns a selected regex match or null. |
| `concat` | variadic values | Joins non-null values without a separator. |
| `concat_ws` | separator, variadic values | Joins non-null values with the separator. |
| `inet_aton` | IPv4 text | Returns network-order-normalized decimal IPv4 value or null. |

Split and match functions return null for SQL null inputs or out-of-range indexes. Empty split tokens generate an SQLite error. Regex compilation errors are logged and returned as SQL errors. Regex size is limited by the hidden `regex_max_size` flag. Concatenation rejects output larger than the SQLite integer length range.

## Source Components

- `sqlite_util.h`: connection wrappers, manager, planner, query declarations, and `Opcode`.
- `sqlite_util.cpp`: plugin registration, execution, authorization, connection initialization, result conversion, and type inference.
- `sqlite_string.cpp`: string and IPv4 SQL functions; the listed `sockaddr` and `sockaddr_in` components support address conversion.

See the parent [Osquery Sql](../osquery-sql.md) document for the complete module architecture.