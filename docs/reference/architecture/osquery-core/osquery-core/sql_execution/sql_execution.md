# SQL Execution and Scheduled Results

The SQL Execution and Scheduled Results sub-module connects SQLite virtual tables to osquery table plugins and tracks scheduled-query history.

## Core Components

- `Constraint` and `ConstraintList` represent column predicates and evaluate them with SQLite affinity semantics.
- `QueryContext` carries constraints, selected columns, cache state, and expansion helpers to table generators.
- `VirtualTableContent` stores table metadata, aliases, transient planner data, and cache entries.
- `DiffResults` contains added and removed rows.
- `QueryPerformance` records execution, timing, memory, and output statistics.
- `ScheduledQuery` describes schedule metadata and options.
- `QueryLogItem` combines query results with identity, epoch, counter, time, and decorations.

## Query Flow

SQLite supplies virtual-table constraints and selected-column information. The table layer converts that information into a `QueryContext`; a `TablePlugin` then generates or yields rows. Scheduled queries persist their prior results, compare new rows with the historical set, and serialize the resulting snapshot or differential record.

```mermaid
flowchart LR
    SQLite["SQLite planner"] --> Context["QueryContext"]
    Context --> Table["TablePlugin"]
    Table --> Rows["QueryData"]
    Rows --> History["Persistent query history"]
    History --> Diff["DiffResults"]
    Diff --> LogItem["QueryLogItem"]
    LogItem --> JSON["JSON or event output"]
```

## Table Optimization

Table implementations should inspect `hasConstraint`, `iteritems`, `isColumnUsed`, and cache helpers before collecting expensive system data. A table can use a complete `generate` result or a coroutine-backed `generator`. Table attributes identify utility, cacheable, event-based, user-based, pending, and other behaviors.

## Source Locations

See [Osquery Core sources](https://github.com/flamingo-stack/osquery/tree/main/osquery/core) for `tables.h`, `query.h`, `sql/diff_results.h`, `sql/query_performance.h`, and `sql/scheduled_query.h`.
