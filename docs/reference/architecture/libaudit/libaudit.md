# Libaudit

The Libaudit module provides the generated lookup-table declarations used by the bundled audit-library integration. Its exposed core component is `transtab`, a compact mapping record that associates an integer value with an offset into a shared string table. The same generated interface also contains inline conversion helpers for translating between strings and integer values.

Libaudit is a low-level, build-time library component rather than an osquery table or user-facing service. It supports efficient conversion of audit-related names and values while keeping the generated data separate from the lookup algorithms.

Source: [Libaudit generated lookup-table declarations](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/libaudit/generated/gen_tables.h)

## Purpose and Responsibilities

Libaudit has a deliberately narrow responsibility:

- Define the `transtab` record used by generated lookup tables.
- Provide ASCII-aware character classification macros for generated code.
- Convert a string to an integer with a binary search over sorted string offsets.
- Convert an integer to a string with either direct indexing or binary search.
- Return a failure result when a value or name is absent from the generated tables.

The generated header does not own audit event collection, operating-system interaction, query execution, or result formatting. Those concerns belong to higher layers of the osquery runtime, including Linux audit event support and event-backed tables.

## Architecture Overview

Libaudit is organized around a generated data layer and small, header-local algorithms. Generated source data supplies string storage and table arrays; the inline helpers interpret those arrays; callers receive either a numeric value or a pointer into the string storage.

```mermaid
flowchart TD
    SourceData["Generated audit names and values"] --> Tables["Generated lookup tables"]
    Tables --> Algorithms["Inline conversion helpers"]
    Algorithms --> NameToValue["String to integer"]
    Algorithms --> ValueToName["Integer to string"]
    NameToValue --> Caller["Audit-library caller"]
    ValueToName --> Caller
```

The core component in the module tree is:

| Component | Role |
| --- | --- |
| `transtab` | Stores one integer value and the offset of its corresponding string in a shared string table. |

The surrounding generated header also defines helper routines and macros that operate on generated tables. They are implementation context for `transtab`, even though the module tree identifies the structure as the core indexed component.

## Core Data Structure

### `transtab`

`transtab` is a two-field C structure:

```c
struct transtab {
    int value;
    unsigned offset;
};
```

- `value` is the integer representation of an audit-related token or property.
- `offset` identifies the beginning of the corresponding string within a shared character buffer.

Using an offset instead of embedding a string pointer keeps generated tables compact and relocatable. The generated lookup code combines the offset with the base address of the string buffer when it returns a name.

## Lookup Algorithms

### String-to-Integer Lookup

The `s2i__` helper searches a sorted table of string offsets with binary search. At each step it compares the requested string with the string beginning at the current offset. When the comparison is equal, the corresponding integer from the parallel integer table is written to the caller-provided output location.

```mermaid
flowchart TD
    Request["Input string"] --> Bounds["Set search bounds"]
    Bounds --> Probe["Select middle entry"]
    Probe --> Compare["Compare with table string"]
    Compare --> Match{{"Match?"}}
    Match -->|"Yes"| ReturnValue["Write integer value"]
    Match -->|"No, input is smaller"| LowerHalf["Search lower half"]
    Match -->|"No, input is larger"| UpperHalf["Search upper half"]
    LowerHalf --> Probe
    UpperHalf --> Probe
    Compare --> Missing{{"Bounds exhausted?"}}
    Missing -->|"Yes"| ReturnFailure["Return not found"]
```

The helper returns `1` when it finds a match and `0` otherwise. The caller must provide valid parallel tables and an output pointer. The lookup assumes that the string table entries are sorted according to the comparison used by `strcmp`.

### Integer-to-String Lookup by Direct Index

The `i2s_direct__` helper is intended for dense integer ranges. It first checks whether the requested value falls between the supplied minimum and maximum. It then uses the value relative to the minimum as an array index.

An offset of `-1u` represents an unassigned value. For an assigned value, the helper returns a pointer into the shared string buffer; for an out-of-range or unassigned value, it returns `NULL`.

This approach provides constant-time lookup when the integer domain is sufficiently compact and predictable.

### Integer-to-String Lookup by Binary Search

The `i2s_bsearch__` helper supports sparse integer values. It searches an integer table in ascending order and, on a match, uses the corresponding string offset to return a pointer into the shared string buffer.

This approach uses logarithmic lookup time without requiring an array slot for every value in the integer range.

## Data Flow

The generated tables use parallel representations: one character buffer stores names, while offset arrays identify each name and integer arrays provide the associated values. `transtab` expresses the same relationship as a compact record when a generated table needs a value and string offset together.

```mermaid
flowchart LR
    Input["Caller input"] --> Select["Select lookup direction"]
    Select -->|"Name to value"| StringTable["Sorted string offsets"]
    Select -->|"Value to name"| IntegerTable["Direct or sorted integer table"]
    StringTable --> Search["Binary search"]
    IntegerTable --> Search
    Search --> Offset["Resolved string offset"]
    Search --> Number["Resolved integer"]
    Offset --> Buffer["Shared string buffer"]
    Buffer --> Name["String pointer"]
    Number --> Result["Integer result"]
```

## Component Interaction

Libaudit sits below osquery's audit-aware runtime components. A typical interaction is conceptual rather than an API endpoint flow:

1. Generated audit metadata defines names, integer values, and string offsets.
2. A caller receives or constructs an audit-related name or value.
3. The caller invokes the appropriate generated lookup helper.
4. The helper searches a sorted table or indexes a dense table.
5. The helper returns a value, a string pointer, or a not-found result.
6. The caller continues audit event decoding or metadata interpretation.

```mermaid
sequenceDiagram
    participant Caller as Audit caller
    participant Lookup as Libaudit lookup helper
    participant Table as Generated tables
    participant Strings as Shared string buffer
    Caller->>Lookup: Request name or value conversion
    Lookup->>Table: Search offsets and integer values
    Table-->>Lookup: Matching entry or no match
    Lookup->>Strings: Resolve matching offset
    Strings-->>Lookup: String pointer when applicable
    Lookup-->>Caller: Converted value or failure result
```

The module does not establish the audit event subscription, receive kernel messages, or publish osquery rows. It only supplies the compact generated lookup mechanism that a higher-level caller can use while decoding or labeling audit data.

## Build and Platform Considerations

The module is located under the CMake-managed library sources at `libraries/cmake/source/libaudit/generated/gen_tables.h`. The file is generated-style code and includes standard C headers for size and integer-related types. The lookup implementation assumes ASCII ordering for the `GT_ISUPPER` and `GT_ISLOWER` macros and relies on the ordering behavior of `strcmp` for string searches.

The module tree identifies one `libaudit` component rather than separate platform-specific variants. This indicates that the documented interface is shared at the generated-header level. Platform-specific audit behavior, if any, is expected to be handled by the callers or by the generated tables selected during the build.

## Correctness and Failure Behavior

The lookup routines use simple sentinel and return-value conventions:

- `s2i__` returns `1` for a successful string match and `0` when no match exists.
- `s2i__` writes to the output integer only when a match is found.
- `i2s_direct__` returns `NULL` for values outside the configured range.
- `i2s_direct__` also returns `NULL` when the selected slot contains the `-1u` sentinel.
- `i2s_bsearch__` returns `NULL` when the integer is absent.
- Successful integer-to-string lookups return pointers into the caller-supplied string buffer; the helper does not allocate or copy memory.

Because the routines operate on caller-supplied arrays and buffers, table consistency is a build-time responsibility. The string offsets, integer values, table lengths, and sort order must agree with one another.

## Performance Characteristics

- String-to-integer lookup is logarithmic in the number of string entries.
- Sparse integer-to-string lookup is logarithmic in the number of integer entries.
- Dense integer-to-string lookup is constant time after the range check.
- Successful name conversion returns a pointer into existing storage and does not allocate memory.
- The generated representation avoids repeating complete strings in each table entry by storing offsets into one shared buffer.

These properties are appropriate for metadata conversion in event-processing paths where predictable lookup cost and low allocation overhead are useful.

## Maintenance Guidance

Changes to generated lookup tables should preserve the invariants expected by the header:

1. Keep string entries sorted when they are consumed by `s2i__`.
2. Keep integer entries sorted when they are consumed by `i2s_bsearch__`.
3. Keep direct-index tables aligned with their declared minimum and maximum values.
4. Preserve `-1u` as the unused-slot marker for direct lookup tables.
5. Ensure every valid string offset points into the associated string buffer.
6. Keep parallel integer and string-offset arrays the same logical length.
7. Treat returned string pointers as borrowed pointers into the supplied buffer.

The header is generated-style code, so source changes should normally be made in the generator or table-generation inputs rather than by hand-editing emitted declarations. Any regeneration should be checked for consistent table ordering and sentinel values.

## Scope and Boundaries

Libaudit should be understood as a lookup support layer, not as the complete audit subsystem. It does not document or implement:

- Kernel audit transport or netlink communication.
- Audit rule installation or lifecycle management.
- Event subscription and publishing.
- SQL table schemas or query constraints.
- Configuration refresh, logging, or distributed query behavior.
- Memory ownership beyond returning borrowed pointers into supplied storage.

Those responsibilities belong to the surrounding osquery components that consume audit metadata. Libaudit contributes the generated value-name translation primitives used within that larger processing flow.
