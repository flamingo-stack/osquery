# Time Table

The Time Table implements osquery's cross-platform `time` table. It samples the system clock once, derives UTC calendar values and formatted timestamps, records the host's local timezone, and returns one row. The implementation is in [`osquery/tables/utility/time.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/utility/time.cpp).

## Execution Flow

`genTime` calls `getUnixTime`, converts the result to a UTC `tm`, formats weekday and ISO 8601 values, resolves the local timezone, and constructs one `QueryData` row.

```mermaid
flowchart LR
    Query["Table query"] --> Generator["genTime"]
    Generator --> Clock["getUnixTime"]
    Clock --> Utc["UTC tm"]
    Clock --> Local["Local timezone"]
    Utc --> Fields["Calendar and formatted fields"]
    Local --> LocalName["local_timezone"]
    Fields --> Row["One result row"]
    LocalName --> Row
```

## Output Semantics

The UTC-derived columns are `weekday`, `year`, `month`, `day`, `hour`, `minutes`, `seconds`, `timezone`, `unix_time`, `timestamp`, `datetime`, and `iso_8601`. `timezone` is always `UTC` because it describes the calendar fields. `datetime` and `iso_8601` contain the same UTC ISO 8601 value. `local_timezone` is obtained from the host and falls back to `UTC` when unavailable or empty.

On Windows, `win_timestamp` is populated only when the query selects that column. It is assembled from `GetSystemTimeAsFileTime` and represents Windows file time in 100-nanosecond units.

## Platform Behavior

POSIX builds use `localtime_r` and `strftime("%Z")` for the local timezone. Windows uses `GetTimeZoneInformation` and the repository's wide-string conversion utility. UTC formatting remains based on the UTC `tm` on every platform, keeping the calendar fields independent of the local timezone.

## Error Handling and Performance

Formatting and timezone failures are logged but do not prevent the row from being returned. The generator performs one clock read and does not inspect query constraints. The optional Windows timestamp is projection-aware to avoid unnecessary platform API work.

## Core Component

`osquery.osquery.tables.utility.time::tm` is the C time structure used to hold the UTC conversion before fields and formatted strings are copied into the result row. The one-row contract and separation between `timezone = UTC` and `local_timezone` should be preserved when maintaining the table.
