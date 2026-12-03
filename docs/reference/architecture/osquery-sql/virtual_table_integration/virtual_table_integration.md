# Virtual Table Integration

The Virtual Table Integration sub-module adapts osquery table plugins to SQLite's virtual-table API. It creates table schemas from registry metadata, translates SQLite planning and cursor callbacks into `QueryContext` values, retrieves rows from local or extension tables, and supports controlled writes for extension-backed tables.

## Responsibilities

- Register one SQLite module for each table name.
- Attach registered tables to each optimized SQLite connection.
- Declare schemas, aliases, hidden columns, indexes, and table attributes.
- Translate SQLite constraints and selected-column bitsets into osquery context.
- Execute table plugins as materialized row producers or pull generators.
- Expose rows through SQLite cursor callbacks.
- Route extension INSERT, UPDATE, and DELETE requests through the table registry.
- Enforce required-column, user-based, and event-based table rules.

## Runtime Objects

### `VirtualTable`

`VirtualTable` contains SQLite's base virtual-table object, shared `VirtualTableContent`, and the `SQLiteDBInstance` associated with the query. The content stores the table name, column descriptors, aliases, attributes, constraint sets, used columns, and cached state.

### `BaseCursor`

`BaseCursor` stores the SQLite cursor, optional planner identifier, materialized rows, optional pull generator, current generated row, current row index, and row count. The same cursor structure supports both ordinary `TablePlugin::generate` results and generator-based tables.

### `sqlite3_module`

`getVirtualTableModule` builds and caches a SQLite module callback table. It supplies create, connect, best-index, disconnect, destroy, open, close, filter, next, end-of-file, column, and rowid callbacks. Extension tables additionally receive `xUpdate`.

## Attachment Lifecycle

`attachVirtualTables` enumerates table plugins in the registry, requests their column metadata, skips tables marked `PENDING`, and calls `attachTableInternal`. Attachment registers the module with SQLite and creates a temporary virtual table using the table's name. `detachTableInternal` drops the temporary table.

Table enablement is checked before registration. A disabled table is skipped without failing connection creation. A table's schema is requested from the registry during `xCreate`; malformed or unavailable metadata causes SQLite table creation to fail.

```mermaid
flowchart LR
    Registry["Table registry"] --> Metadata["Column and attribute metadata"]
    Metadata --> Create["Create virtual-table declaration"]
    Create --> Module["Register sqlite3_module"]
    Module --> Temp["Create temporary virtual table"]
    Temp --> Query["SQLite query planner"]
    Query --> Callbacks["xBestIndex and xFilter"]
    Callbacks --> Plugin["Table plugin or extension"]
    Plugin --> Cursor["xColumn, xNext, xEof, xRowid"]
```

## Schema and Metadata

During `xCreate`, the bridge requests a table's `columns` action. Ordinary columns are recorded with their names, declared types, and `ColumnOptions`. Extension columns can receive default index options when `extensions_default_index` is enabled. Alias records create views, while column aliases are represented as hidden columns mapped to their target column index.

Table attributes are retained for later checks. These attributes can identify event-based tables, user-based tables, pending tables, and other behavior expressed by the osquery table contract.

## Constraint Planning

`xBestIndex` receives SQLite's available constraints and used-column bitset. It accepts usable constraints for indexed, additional, or required columns, rejects unsuitable ordered comparisons on text columns, and records each accepted constraint under a generated index number. The estimated cost is low for usable indexed access and is set to a large error-state value when required constraints are absent.

Required columns are distinct from ordinary indexes: a table such as a file-hash table can require a path constraint before it will scan. Used-column tracking allows a table plugin to avoid generating data for columns that the query does not request. Column aliases are resolved back to their real columns before the context is populated.

## Filtering and Row Generation

`xFilter` restores the constraint set selected by SQLite, converts `sqlite3_value` arguments to expressions, and stores constraints in a `QueryContext`. It also transfers the requested cache mode, column affinity, used-column set, and used-column bitset.

Before generating rows, it checks:

- Whether required constraints are satisfied.
- Whether a user-based table has an appropriate user context.
- Whether event-based tables are usable while events are enabled.
- Whether a repeated scan should be delayed by `table_delay`.

A failed required constraint returns `SQLITE_CONSTRAINT`. Other unsatisfied conditions produce warnings and, where appropriate, a schema-documentation hint in the shell.

The bridge then selects the implementation path:

1. A local table plugin with a pull generator is exposed incrementally through `BaseCursor::generator`.
2. A local table plugin without a generator returns materialized `TableRows`.
3. An extension table is called through the registry with a `generate` request and its response is converted to table rows.

Exceptions are reported through the virtual-table error message. `ignore_table_exceptions` controls whether they are converted into SQLite errors or allowed to propagate.

## Cursor Callbacks

- `xOpen` allocates a cursor and assigns a planner-visible identifier.
- `xClose` releases the cursor.
- `xFilter` initializes constraints and generates or starts generating rows.
- `xColumn` asks the current row to write a value into SQLite's result context.
- `xNext` advances a materialized row or pulls the next generated row.
- `xEof` reports completion and releases generator state when finished.
- `xRowid` returns a row identifier supplied by the current row.
- `xDestroy` releases the virtual-table object.

The callbacks use the table content attached to the virtual table rather than re-querying schema metadata for every value.

## Extension Writes

Extension tables can opt into write support. `xUpdate` distinguishes delete, insert, and update calls using SQLite's argument conventions. It validates the number and types of values against table descriptors, serializes values as a JSON array, and forwards an action request through the table registry.

The response status is mapped as follows:

- `readonly` becomes `SQLITE_READONLY` with a table-specific message.
- `failure` becomes `SQLITE_ERROR` with the extension's message.
- `constraint` becomes `SQLITE_CONSTRAINT`.
- `success` completes the operation and supplies an insert row ID when required.
- Missing or unknown status fields become `SQLITE_ERROR`.

Required and indexed columns reject null values during serialization. Integer, floating-point, text, blob, and nullable values are validated against the declared `ColumnType` before they reach the extension.

## Concurrency and State Cleanup

Schema attachment is protected by the connection's attachment lock because extension APIs can otherwise access non-thread-safe SQLite resources concurrently. Query-specific constraints, caches, used columns, and affected-table attributes are held on `SQLiteDBInstance` and cleared after the query completes.

The bridge records affected tables during `xBestIndex` and `xFilter`. Higher-level SQL code uses those records to detect event-based results and to decide whether cache data can be reused.

## Diagnostics

The `planner` shell flag prints cursor creation, constraint evaluation, selected indexes, filtering, scanning, and generated row counts. `table_delay` can make repeated scans observable and can help reproduce timing-sensitive behavior. Errors from registry calls and extension responses are surfaced through SQLite's virtual-table error buffer when possible.

## Source Components

- `virtual_table.h`: `BaseCursor`, `VirtualTable`, attachment declarations, and the virtual-table integration boundary.
- `virtual_table.cpp`: SQLite callback implementation, schema construction, constraint planning, row generation, extension updates, and attachment.

See the parent [Osquery Sql](../osquery-sql.md) document for the execution layer that owns each connection and invokes the virtual-table bridge.