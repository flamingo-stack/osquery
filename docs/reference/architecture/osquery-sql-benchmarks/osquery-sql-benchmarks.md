# Osquery Sql Benchmarks

The Osquery Sql Benchmarks module measures the cost of executing SQL against osquery virtual tables. It is a Google Benchmark suite implemented in `osquery/sql/benchmarks/sql_benchmarks.cpp`. The suite constructs representative table plugins, registers them with the table registry, attaches them to SQLite database connections, and repeatedly executes queries while Google Benchmark records timing data.

The module is benchmark and test infrastructure rather than a production table provider. Its purpose is to isolate SQL and virtual-table overhead across several data-generation strategies, table sizes, connection lifetimes, and schema shapes.

Source: [`osquery/sql/benchmarks/sql_benchmarks.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/sql/benchmarks/sql_benchmarks.cpp)

## Purpose And Scope

The Osquery Sql Benchmarks module evaluates several layers of the SQL path:

- Table-registry dispatch through the `table` registry.
- Virtual-table schema discovery and attachment to SQLite.
- Materialized row generation through `TablePlugin::generate`.
- Incremental row production through the `RowYield` generator interface.
- Query execution against short, long, and wide virtual tables.
- The effect of unique database connections versus the persistent database connection.
- Basic SQL execution and SQLite metadata lookup.

The benchmark code deliberately uses synthetic rows. The short table produces two rows, the long table produces 1,000 rows, and the wide table produces 20 integer columns with a configurable row count. This keeps the measured workload deterministic and makes changes in SQL infrastructure easier to compare.

## Architecture Overview

The module sits between Google Benchmark, osquery's table registry, the SQLite-backed SQL layer, and virtual-table adapters.

```mermaid
flowchart LR
    GoogleBenchmark["Google Benchmark"] --> BenchmarkCases["SQL Benchmark Cases"]
    BenchmarkCases --> TableRegistry["Table Registry"]
    TableRegistry --> TablePlugins["Synthetic Table Plugins"]
    BenchmarkCases --> SQLiteManager["SQLite Database Manager"]
    SQLiteManager --> VirtualTable["Virtual Table Attachment"]
    VirtualTable --> SQLExecution["SQL Query Execution"]
    SQLExecution --> TablePlugins
    SQLExecution --> Results["Query Results"]
```

The module consumes APIs supplied by the surrounding osquery SQL and table subsystems. The module tree identifies `osquery-core` as the source of table concepts such as `QueryContext`, `Constraint`, and `VirtualTableContent`, while `osquery-sql` supplies SQLite virtual-table and SQL execution types such as `VirtualTable`, `BaseCursor`, and `sqlite3_module`. The benchmark file uses these subsystem APIs through `osquery/core/core.h`, `osquery/core/tables.h`, `osquery/sql/sql.h`, and `osquery/sql/virtual_table.h`.

## Component Relationships

The implementation has two layers of components:

1. **Synthetic table plugins** define schemas and rows.
2. **Benchmark functions** assemble those plugins with registries, database connections, virtual-table attachments, and SQL queries.

```mermaid
classDiagram
    class TablePlugin {
        <<osquery core>>
        +columns()
        +generate(QueryContext)
        +usesGenerator()
        +generator(RowYield, QueryContext)
    }
    class BenchmarkTablePlugin {
        +columns()
        +generate(QueryContext)
    }
    class BenchmarkTableYieldPlugin {
        +usesGenerator()
        +generator(RowYield, QueryContext)
    }
    class BenchmarkLongTablePlugin {
        +columns()
        +generate(QueryContext)
    }
    class BenchmarkWideTablePlugin {
        +columns()
        +generate(QueryContext)
    }
    class BenchmarkWideTableYieldPlugin {
        +usesGenerator()
        +generator(RowYield, QueryContext)
    }
    TablePlugin <|-- BenchmarkTablePlugin
    BenchmarkTablePlugin <|-- BenchmarkTableYieldPlugin
    TablePlugin <|-- BenchmarkLongTablePlugin
    TablePlugin <|-- BenchmarkWideTablePlugin
    BenchmarkWideTablePlugin <|-- BenchmarkWideTableYieldPlugin
```

`BenchmarkTablePlugin` is the compact baseline. `BenchmarkTableYieldPlugin` preserves its schema and row values but emits rows through the generator callback. `BenchmarkLongTablePlugin` keeps the schema narrow while increasing the number of generated rows. `BenchmarkWideTablePlugin` keeps the row count configurable while generating 20 integer columns. `BenchmarkWideTableYieldPlugin` combines the wide schema with incremental row yielding.

## Synthetic Table Plugins

### Benchmark Table Plugin

`BenchmarkTablePlugin` declares two columns:

| Column | Type | Values |
| --- | --- | --- |
| `test_int` | `INTEGER_TYPE` | `0` |
| `test_text` | `TEXT_TYPE` | absent on the first row, `hello` on the second row |

Its materialized `generate` implementation returns two rows. The first row contains only `test_int`; the second contains both columns. This intentionally exercises rows with a missing optional value rather than making every row identical.

`BenchmarkTablePlugin` is also the base class for `BenchmarkTableYieldPlugin`. The derived plugin reports `usesGenerator() == true` and emits the same two logical rows through `RowYield`.

### Benchmark Long Table Plugin

`BenchmarkLongTablePlugin` exposes the same two-column schema as the compact baseline, but its `generate` method appends 1,000 rows. Every row contains `test_int = 0` and `test_text = hello`. It is used to observe the cost of processing a larger materialized result set without changing column breadth.

### Benchmark Wide Table Plugin

`BenchmarkWideTablePlugin` creates 20 integer columns named `test_0` through `test_19`. Its row count is controlled by the file-level `kWideCount` variable. Each generated row sets every column to the string value `0`.

`BenchmarkWideTableYieldPlugin` uses the same schema and row shape but emits each row through `RowYield`. Because `kWideCount` is shared by both wide plugins, each wide benchmark sets it from `benchmark::State::range(1)` before entering its measurement loop.

## Benchmark Execution Flow

Each benchmark follows the Google Benchmark state loop. Setup work generally happens before `KeepRunning()` so that registration, schema lookup, connection creation, and table attachment are not accidentally included in every iteration. Query execution and affected-table cleanup happen inside the loop.

```mermaid
sequenceDiagram
    participant Runner as "Google Benchmark Runner"
    participant Case as "Benchmark Function"
    participant Registry as "Table Registry"
    participant SQLite as "SQLite Database"
    participant Table as "Virtual Table Plugin"
    Runner->>Case: Start benchmark state
    Case->>Registry: Register synthetic table
    Case->>Registry: Request columns
    Case->>SQLite: Create or obtain connection
    Case->>SQLite: Attach virtual table
    loop Each measured iteration
        Case->>SQLite: Execute SELECT query
        SQLite->>Table: Generate or yield rows
        Table-->>SQLite: Return query rows
        SQLite-->>Case: Return QueryData
        Case->>SQLite: Clear affected tables
    end
    Case-->>Runner: Report measurements
```

The exact setup differs by benchmark. The registry-only case repeatedly invokes the table plugin directly. The internal SQL cases attach a virtual table once and query it repeatedly. The global and unique variants intentionally move connection acquisition and attachment into the measured loop to expose connection lifecycle overhead.

## Benchmark Catalog

### `SQL_virtual_table_registry`

This benchmark registers `BenchmarkTablePlugin` under the name `benchmark`. During each measurement iteration it calls the table registry with the `generate` action:

```cpp
Registry::call("table", "benchmark", {{"action", "generate"}}, res);
```

It measures registry dispatch and direct materialized row generation without attaching SQLite or executing SQL.

### `SQL_virtual_table_internal`

This benchmark registers the compact materialized table, requests its columns, obtains a unique SQLite database connection, and attaches the table once. Each iteration executes:

```sql
select * from benchmark
```

The benchmark therefore measures repeated SQL execution through an already attached virtual table on a unique database connection.

### `SQL_virtual_table_internal_yield`

This is the generator-based counterpart to `SQL_virtual_table_internal`. It registers `BenchmarkTableYieldPlugin`, attaches it to a unique connection, and repeatedly selects all rows from `benchmark_yield`. Comparing this case with the materialized version isolates the effect of row-by-row yielding for the same logical data.

### `SQL_virtual_table_internal_global`

This benchmark uses `SQLiteDBManager::get()` to obtain the persistent database connection inside each iteration. It then attaches the compact table and queries it. The case includes repeated access to the global connection and repeated attachment work, making it useful for measuring the persistent-connection path rather than only query execution.

### `SQL_virtual_table_internal_unique`

This benchmark uses `SQLiteDBManager::getUnique()` inside each iteration, attaches the compact table, and executes the same query as the global variant. It exposes the cost of creating a fresh database context for every measured iteration.

### `SQL_virtual_table_internal_long`

This case attaches `BenchmarkLongTablePlugin` to a unique connection once and repeatedly executes:

```sql
select * from long_benchmark
```

It measures the SQL and virtual-table path when the result contains 1,000 materialized rows.

### `SQL_virtual_table_internal_wide`

This benchmark attaches the 20-column materialized wide table once. Its registered argument pairs are `(0, 1)`, `(0, 10)`, `(0, 100)`, and `(0, 1000)`. The second argument becomes `kWideCount`, so the cases generate 1, 10, 100, or 1,000 rows. The first argument is retained as the first benchmark argument and is not used by the implementation.

The query is:

```sql
select * from wide_benchmark
```

This benchmark varies row count while holding column count at 20.

### `SQL_virtual_table_internal_wide_yield`

This is the generator-based equivalent of the wide materialized benchmark. It uses the same four row-count argument pairs and the same 20-column schema, but `BenchmarkWideTableYieldPlugin` emits rows through `RowYield`.

The materialized and yield variants should be compared at the same row-count argument. Differences then primarily reflect row production and virtual-table cursor behavior rather than schema or result-size changes.

### `SQL_select_metadata`

This benchmark creates a unique database connection and repeatedly executes:

```sql
select count(*) from sqlite_temp_master;
```

It provides a SQLite metadata baseline without an osquery synthetic table in the query.

### `SQL_select_basic`

This benchmark constructs an `SQLInternal` object for:

```sql
select * from benchmark
```

Unlike the explicit `queryInternal` cases, it relies on the SQL abstraction's normal internal execution path. The benchmark is intended as a basic SQL execution comparison for an already available `benchmark` table.

## Data And State Flow

```mermaid
flowchart TD
    State["Benchmark State"] --> Width["Set kWideCount for wide cases"]
    State --> Register["Register Table Plugin"]
    Register --> Schema["Request Table Columns"]
    Schema --> Attach["Attach Virtual Table"]
    Attach --> Query["Run SELECT"]
    Query --> Materialized["Materialized generate"]
    Query --> Yielded["RowYield generator"]
    Materialized --> Rows["QueryData rows"]
    Yielded --> Rows
    Rows --> Clear["Clear Affected Tables"]
    Clear --> Query
```

The normal row path creates a `TableRows` collection and returns it to the SQL layer. The generator path creates one row at a time and passes it to the supplied yield callback. Both paths ultimately provide SQLite with the same logical result shape for their corresponding benchmark.

## Connection And Attachment Strategies

The connection strategy is a key part of the module's coverage:

| Benchmark family | Connection behavior | Attachment behavior | Main comparison |
| --- | --- | --- | --- |
| Registry | No SQLite connection | No attachment | Registry and plugin generation |
| Internal | Unique connection before loop | Once before loop | Querying an attached table |
| Internal Yield | Unique connection before loop | Once before loop | Materialized versus yielded rows |
| Internal Global | Persistent connection inside loop | Inside loop | Persistent connection lifecycle |
| Internal Unique | Unique connection inside loop | Inside loop | Fresh connection lifecycle |
| Long | Unique connection before loop | Once before loop | Larger materialized result |
| Wide | Unique connection before loop | Once before loop | Wider rows and variable row count |
| Wide Yield | Unique connection before loop | Once before loop | Wide materialized versus yielded rows |

After each query, the benchmark calls `clearAffectedTables()` on the database connection. This keeps affected-table state from accumulating across iterations and makes repeated measurements more independent.

## Build And Runtime Considerations

The source includes Google Benchmark and osquery SQL, table, registry, and virtual-table headers. The benchmark executable or test target must therefore be built with the benchmark library and the corresponding osquery SQL infrastructure available.

The benchmark registrations are created by the `BENCHMARK` macros. The source does not define a command-line entry point or a custom output format; those responsibilities belong to the Google Benchmark harness and the build target that links this translation unit.

The benchmark names are:

- `SQL_virtual_table_registry`
- `SQL_virtual_table_internal`
- `SQL_virtual_table_internal_yield`
- `SQL_virtual_table_internal_global`
- `SQL_virtual_table_internal_unique`
- `SQL_virtual_table_internal_long`
- `SQL_virtual_table_internal_wide`
- `SQL_virtual_table_internal_wide_yield`
- `SQL_select_metadata`
- `SQL_select_basic`

## Interpretation Guidance

When comparing results, keep the following distinctions explicit:

- Registry results are not SQL results. They exclude SQLite attachment and query processing.
- Materialized and yielded cases use different row-delivery mechanisms, even when their logical rows match.
- Global and unique cases include connection and attachment operations in every iteration, unlike the corresponding internal cases.
- Long-table results primarily vary row volume, while wide-table results vary both row volume and the amount of per-row column data.
- The wide benchmark's first argument is currently unused; only `state.range(1)` affects generated row count.
- `SQL_select_basic` assumes the `benchmark` table is available through the surrounding SQL setup. Its source does not register or attach that table itself.

For reliable comparisons, run the same benchmark family with the same Google Benchmark settings, compare materialized and yield variants at matching data sizes, and report connection strategy separately from query throughput.

## Maintenance Notes

Changes to the synthetic schemas or row counts alter the meaning of historical benchmark results. In particular:

- Changing column names or types affects schema discovery and SQLite binding costs.
- Changing the two-row baseline affects registry and compact virtual-table comparisons.
- Changing `kWideCount` handling changes the interpretation of the registered argument pairs.
- Moving setup code across the `KeepRunning()` boundary changes what is measured.
- Removing `clearAffectedTables()` can introduce state carried between iterations.

When adding a benchmark, keep setup and measurement boundaries explicit, use a distinct registered table name when needed, and document whether connection creation, table attachment, row generation, or SQL execution is part of the measured operation.
