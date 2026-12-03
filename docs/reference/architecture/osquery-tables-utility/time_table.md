# Time Table

The Time Table module implements osquery's cross-platform `time` table generator. It samples the current system clock once per query, derives UTC calendar fields and formatted timestamps, records the local timezone, and exposes an additional Windows file-time value when requested. The implementation is in `osquery/tables/utility/time.cpp` and is represented by the `osquery.osquery.tables.utility.time::tm` core component.

## Purpose and Scope

The Time Table provides a single-row snapshot of the host's current time. Its design separates the canonical time values from the host's local timezone metadata:

- Calendar fields and the primary formatted values are derived from UTC.
- `local_timezone` identifies the host's local timezone when the platform can provide it.
- `timezone` is explicitly reported as `UTC` for the calendar fields.
- Windows can optionally expose a native 100-nanosecond file-time timestamp.
- Formatting failures are logged, while the query still returns a row with the values that were successfully produced.

The table is a read-only observation. It does not maintain state, alter the system clock, or use query constraints to change the calculation.

## Architecture Overview

The module is a thin table-generation layer over osquery's system-time and table APIs. The generator obtains one Unix timestamp, converts it into UTC and local representations, formats selected values, and returns one row.

```mermaid
flowchart LR
    Query["Table query"] --> Generator["genTime(QueryContext)"]
    Generator --> Clock["getUnixTime()"]
    Clock --> Unix["Unix timestamp"]
    Unix --> Utc["UTC struct tm"]
    Unix --> Local["Local timezone representation"]
    Utc --> Fields["Calendar fields"]
    Utc --> Formats["Timestamp strings"]
    Local --> LocalName["local_timezone"]
    Generator --> Row["One result row"]
    Fields --> Row
    Formats --> Row
    LocalName --> Row
    Generator --> Windows["Windows file-time path"]
    Windows --> Row
```

### Component Responsibilities

| Component | Responsibility |
| --- | --- |
| `genTime` | Coordinates sampling, conversion, formatting, platform-specific handling, and row construction. |
| `getUnixTime` | Supplies the Unix timestamp used as the snapshot's source value. |
| UTC `struct tm` | Supplies the calendar fields, weekday, and UTC-formatted strings. |
| `localtime_r` or Windows timezone APIs | Supplies the host's local timezone name. |
| `toAsciiTime` | Produces the table's primary timestamp string from the UTC time structure. |
| `QueryContext` | Indicates whether the optional Windows column was requested. |
| `Row` and `QueryData` | Represent the single output record and its result collection. |

## Query Execution Flow

The generator samples the clock once at the beginning of execution. All regular fields therefore describe the same sampled instant, subject to the normal limits of clock conversion and formatting APIs.

```mermaid
sequenceDiagram
    participant Caller as "Table caller"
    participant Generator as "genTime"
    participant Clock as "System time"
    participant Formatter as "Time conversion APIs"
    participant Result as "QueryData"
    Caller->>Generator: Request time table row
    Generator->>Clock: Read current Unix time
    Clock-->>Generator: time_t value
    Generator->>Formatter: Convert value to UTC
    Formatter-->>Generator: UTC struct tm
    Generator->>Formatter: Resolve local timezone name
    Formatter-->>Generator: Local timezone or failure
    Generator->>Formatter: Format weekday and ISO 8601 values
    Formatter-->>Generator: Strings or failure
    Generator->>Result: Populate one Row
    Result-->>Caller: Return one-row QueryData
```

## Time Representation

The implementation uses the sampled `time_t` value as the canonical instant. It converts that value to a UTC `struct tm` and stores the resulting calendar fields as SQL integers.

| Column | Type | Source and semantics |
| --- | --- | --- |
| `weekday` | Text | Full weekday name formatted from the UTC `struct tm`, such as `Monday`. |
| `year` | Integer | UTC year, with `1900` added to `tm_year`. |
| `month` | Integer | UTC month, with `1` added to zero-based `tm_mon`. |
| `day` | Integer | UTC day of the month from `tm_mday`. |
| `hour` | Integer | UTC hour from `tm_hour`. |
| `minutes` | Integer | UTC minute from `tm_min`. |
| `seconds` | Integer | UTC second from `tm_sec`. |
| `timezone` | Text | Constant `UTC`, describing the calendar fields above. |
| `local_timezone` | Text | Host-local timezone name. Falls back to `UTC` when unavailable or empty. |
| `unix_time` | Integer | The sampled Unix timestamp. |
| `timestamp` | Text | ASCII timestamp generated from the UTC time structure by `toAsciiTime`. |
| `datetime` | Text | UTC ISO 8601 string in the form `YYYY-MM-DDTHH:MM:SSZ`. |
| `iso_8601` | Text | Duplicate of `datetime` for schema compatibility and discoverability. |
| `win_timestamp` | Integer | Windows-only system file time in 100-nanosecond units, populated when requested. |

The `win_timestamp` column is conditional in the implementation. It is only calculated when `QueryContext::isColumnUsed` reports that the column is needed, avoiding the Windows API call for queries that do not request it.

## Platform-Specific Behavior

### POSIX-Like Platforms

On non-Windows platforms, the generator calls `localtime_r` with the same sampled Unix timestamp and formats the local timezone using `strftime` with `%Z`. The local timezone buffer is limited to four characters plus a terminator. If formatting fails, an error is logged and the eventual `local_timezone` value falls back to `UTC`.

UTC weekday and ISO 8601 values are formatted from the UTC structure, not the local structure. This keeps the calendar fields and formatted UTC values internally consistent even when the host timezone is different from UTC.

### Windows

On Windows, the implementation obtains the local timezone name through `GetTimeZoneInformation` and converts the returned wide string with `wstringToString`. A `TIME_ZONE_ID_INVALID` result is logged as an error. When `win_timestamp` is requested, `GetSystemTimeAsFileTime` is used to obtain the Windows file-time value, which is assembled into a signed 64-bit integer from the returned high and low words.

The regular calendar and ISO 8601 values remain UTC-based on Windows. The Windows-specific value is an additional precision and interoperability representation rather than a replacement for `unix_time`.

## Formatting and Error Handling

Formatting is intentionally best effort. The generator logs an error when it cannot obtain a local timezone, weekday, or ISO 8601 string, but it continues building and returns the row. This behavior preserves the table's single-row contract while making platform or library failures visible through osquery logging.

The local timezone has an explicit post-processing fallback:

1. Attempt to obtain the platform-specific local timezone name.
2. Store the name if it was successfully produced.
3. Replace an empty value with `UTC`.

The `timezone` column does not use this fallback because it is always the fixed label for the UTC calendar representation. `local_timezone` is the field intended for host-local timezone information.

## Data Flow and Row Construction

```mermaid
flowchart TD
    Start["Start query"] --> Sample["Sample Unix time"]
    Sample --> Convert["Convert to UTC struct tm"]
    Convert --> Calendar["Extract year, month, day, hour, minutes, seconds"]
    Convert --> Weekday["Format weekday"]
    Convert --> Iso["Format ISO 8601"]
    Sample --> UnixColumn["Store unix_time"]
    Sample --> LocalPath["Resolve local timezone"]
    LocalPath --> LocalFallback{{"Timezone available?"}}
    LocalFallback -->|"Yes"| LocalValue["Store local_timezone"]
    LocalFallback -->|"No"| UtcFallback["Use UTC fallback"]
    Convert --> Timestamp["Generate timestamp"]
    Calendar --> Row["Populate one Row"]
    Weekday --> Row
    Iso --> Row
    UnixColumn --> Row
    LocalValue --> Row
    UtcFallback --> Row
    Timestamp --> Row
    Row --> End["Return QueryData"]
```

## Query Context and Performance

The function does not inspect constraints or produce multiple rows. `QueryContext` is used only for the Windows-specific `win_timestamp` projection. The normal execution path performs one clock read, one UTC conversion, one local-time conversion or Windows timezone lookup, and a small number of bounded formatting operations.

Because the function returns a single snapshot, repeated queries can produce different values. Consumers that need a stable value across multiple queries should retain the returned `unix_time` or another timestamp rather than assuming the table is immutable.

## Maintenance Considerations

When changing this module, preserve the following invariants:

- Sample the system clock once so all ordinary columns refer to one instant.
- Keep `timezone` aligned with the UTC-derived calendar fields.
- Keep `local_timezone` separate from the UTC label.
- Preserve the one-row result contract, including when formatting fails.
- Use bounded buffers for `strftime` output and retain error logging for failed conversions.
- Guard Windows-only APIs and columns with the platform conditionals already used by the implementation.
- Treat `datetime` and `iso_8601` as equivalent output values unless the table schema and consumers are deliberately changed together.

## Source Component

The Time Table module is implemented by the `tm` core component in `osquery/tables/utility/time.cpp`. Its public behavior is the `genTime(QueryContext&)` table generator, which assembles the returned `QueryData` record from osquery's system-time utilities and platform APIs.
