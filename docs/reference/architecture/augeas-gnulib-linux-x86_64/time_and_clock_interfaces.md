# Time And Clock Interfaces

The Time And Clock Interfaces module documents the generated GNUlib compatibility headers that normalize C time-related types and declarations for the Linux x86_64 Augeas build. It provides the compile-time interface layer for calendar time, elapsed-time structures, broken-down time, and system time access without implementing a separate runtime clock service.

This module is a child of the Linux x86_64 GNUlib-generated library set. Its inputs are the platform C library headers and GNUlib configuration macros; its outputs are portable declarations and compatibility checks consumed by code that includes the generated `time.h` or `sys/time.h` headers.

## Scope And Responsibilities

The module contains six indexed core components across two generated headers:

| Header | Core components | Primary responsibility |
| --- | --- | --- |
| `lib/sys/time.h` | `timeval` | Defines or imports the seconds and microseconds representation used by system-time interfaces. |
| `lib/time.h` | `__time_t_must_be_integral` | Enforces the POSIX expectation that `time_t` is an integral type. |
| `lib/time.h` | `timespec` | Represents seconds and nanoseconds for high-resolution time values when a platform does not provide a suitable declaration. |
| `lib/time.h` | `tm` | Exposes the platform broken-down calendar-time structure through the standard header chain. |
| `lib/time.h` | `tm_zone` | Represents the time-zone-related structure used by GNU time APIs when those APIs are enabled. |

The supplied generated configuration currently disables most replacement-function branches. Consequently, the headers primarily forward to the native system headers, add portability guards, and retain conditional declarations for platforms or test configurations where GNUlib substitutions are required.

## Position In The Build

The module belongs to the `augeas-gnulib-linux-x86_64` artifact family and is generated from GNUlib sources as part of the Augeas dependency layout. It is not an osquery query table or a standalone executable component.

```mermaid
flowchart TD
    BuildConfig["Augeas GNUlib Linux x86_64 configuration"] --> GeneratedTime["Generated time.h"]
    BuildConfig --> GeneratedSysTime["Generated sys/time.h"]
    NativeTime["Platform time.h"] --> GeneratedTime
    NativeSysTime["Platform sys/time.h"] --> GeneratedSysTime
    GeneratedTime --> Consumers["C and C++ consumers"]
    GeneratedSysTime --> Consumers
    Consumers --> Calendar["Calendar and interval operations"]
```

## Architecture Overview

The implementation is a header-level compatibility boundary with three layers:

1. **System-header delegation**: `include_next` obtains the platform declarations first. Include guards prevent recursive inclusion when a platform header includes itself indirectly.
2. **Type normalization**: GNUlib conditionally supplies `struct timespec` or `struct timeval` only when configuration says the platform definition is missing or unsuitable. In the supplied Linux x86_64 output, those fallback definitions are disabled.
3. **Declaration and diagnostic support**: GNUlib macros provide C linkage, C++ aliases, non-null annotations, and optional portability warnings for time functions.

```mermaid
flowchart LR
    Caller["Caller includes time interface"] --> HeaderGuard["Generated include guard"]
    HeaderGuard --> NativeHeader["include_next native header"]
    NativeHeader --> TypeChecks["Type and platform checks"]
    TypeChecks --> FallbackTypes["Conditional fallback types"]
    TypeChecks --> FunctionAliases["Conditional function aliases"]
    FallbackTypes --> PublicAPI["Portable public interface"]
    FunctionAliases --> PublicAPI
```

## Header Components

### `timeval` In `sys/time.h`

The `timeval` component represents a time value as:

- `tv_sec`, measured in `time_t` seconds.
- `tv_usec`, measured in microseconds as a `long int`.

The generated header first delegates to the system `sys/time.h`. A local `struct timeval` definition is available in the source as a GNUlib fallback, but the generated condition evaluates so that the fallback is not emitted for this Linux x86_64 configuration. The header still supplies the compatibility machinery needed for declarations such as `gettimeofday`.

The `gettimeofday` alias is configured to use the system function. Its C++ alias uses an explicit cast because some glibc declarations use a more specific second parameter type than the portable `void *` form represented by the wrapper. The first pointer argument is marked non-null through `_GL_ARG_NONNULL` when a declaration is emitted.

### `timespec` In `time.h`

The `timespec` component models a timestamp with:

- `tv_sec`, measured in `time_t` seconds.
- `tv_nsec`, measured in nanoseconds as a `long int`.

The generated header contains a fallback definition for systems that do not provide `struct timespec`, provide incompatible member names, or expose the type through another header. The relevant configuration branch is disabled in the supplied output, so the native platform definition remains authoritative for Linux x86_64.

The same header contains conditional declarations for `nanosleep`. Those declarations are enabled only for GNUlib test configurations in this generated file. This means normal consumers do not receive a replacement declaration from this header unless the corresponding build configuration activates it.

### `__time_t_must_be_integral`

The `__time_t_must_be_integral` component is a compile-time conformance check. It declares a bit-field whose width is based on converting `time_t` to an unsigned integer width. If `time_t` is a floating-point type, the declaration becomes invalid and exposes the nonconforming platform during compilation.

This check reflects the POSIX requirement that `time_t` be an integer type. It does not convert values or change the platform definition of `time_t`.

### `tm` And `tm_zone`

The `tm` component is the broken-down calendar-time structure made available through the native `time.h` include chain. The generated header references it in conditional declarations for conversions such as local time, UTC time, formatting, parsing, and calendar-to-epoch conversion.

The `tm_zone` component represents the GNU time-zone extension associated with `struct tm` and the optional `timezone_t` APIs. The declarations for `tzalloc`, `tzfree`, `localtime_rz`, and `mktime_z` are guarded by both `_GNU_SOURCE` and a disabled configuration condition in the supplied file. They therefore document an extension point rather than an active API emitted by this generated configuration.

## Compatibility Macros

The generated headers duplicate a small GNUlib declaration framework so that the compatibility layer works in both C and C++:

| Macro family | Role |
| --- | --- |
| `_GL_EXTERN_C` | Gives declarations C linkage when compiled as C++. |
| `_GL_FUNCDECL_SYS` | Declares a system-provided function. |
| `_GL_FUNCDECL_RPL` | Declares a GNUlib replacement function with an `rpl_` prefix. |
| `_GL_CXXALIAS_SYS` | Provides a C++ namespace alias for a system function. |
| `_GL_CXXALIAS_RPL` | Provides a C++ namespace alias for a replacement function. |
| `_GL_CXXALIAS_SYS_CAST` | Adapts a system declaration whose exact function-pointer signature differs across platforms. |
| `_GL_CXXALIASWARN` | Warns when code uses the global system symbol instead of the GNUlib namespace alias. |
| `_GL_ARG_NONNULL` | Adds compiler non-null attributes where supported. |
| `_GL_WARN_ON_USE` | Emits portability or safety diagnostics for selected functions. |

These macros do not create a general time abstraction. They make the native and replacement declarations selectable and diagnosable at preprocessing and compilation time.

## Include And Decision Flow

The two headers use related but distinct include strategies. The `time.h` wrapper detects partial glibc inclusion, recursive inclusion, and special `__need_*` requests before adding declarations. The `sys/time.h` wrapper detects common system include guards and delegates immediately when the native header is already being processed.

```mermaid
flowchart TD
    IncludeTime["Include generated time.h"] --> PartialCheck{{"Partial or recursive include?"}}
    PartialCheck -->|"Yes"| NativeTime["Delegate to native time.h"]
    PartialCheck -->|"No"| DefineTimeGuard["Define GNUlib time guard"]
    DefineTimeGuard --> NativeTime
    NativeTime --> CheckTypes["Check timespec and time_t"]
    CheckTypes --> NativeTypes["Use native declarations"]
    CheckTypes --> FallbackTypes["Emit configured fallback declarations"]
    IncludeSysTime["Include generated sys/time.h"] --> SysGuard{{"Native sys/time guard already set?"}}
    SysGuard -->|"Yes"| NativeSysTime["Delegate to native sys/time.h"]
    SysGuard -->|"No"| DefineSysGuard["Define GNUlib sys/time guard"]
    DefineSysGuard --> NativeSysTime
    NativeSysTime --> TimevalCheck["Check timeval availability"]
    TimevalCheck --> NativeTimeval["Use native timeval"]
    TimevalCheck --> FallbackTimeval["Emit configured fallback timeval"]
```

## Runtime Data Model

Although this is a compile-time module, its types define the shape of runtime values exchanged with operating-system time APIs.

```mermaid
classDiagram
    class timeval {
        time_t tv_sec
        long tv_usec
    }
    class timespec {
        time_t tv_sec
        long tv_nsec
    }
    class tm {
        broken_down_calendar_fields
        optional_time_zone_metadata
    }
    class time_t {
        integral_epoch_time
    }
    timeval --> time_t : seconds
    timespec --> time_t : seconds
    tm --> time_t : conversion input or output
```

The `tm` fields are supplied by the native C library and are not redefined by the generated header in the shown configuration. The diagram therefore describes the relationship documented by the declarations rather than asserting a complete platform-specific field list.

## Function Interface Coverage

The generated source contains conditional support for the following families of operations:

- `gettimeofday`, using `timeval` for wall-clock access.
- `nanosleep`, using `timespec` for requested and remaining intervals in GNUlib test builds.
- `tzset`, for initializing process time-zone conversion information when port checks enable it.
- `mktime`, `localtime_r`, and `gmtime_r`, for converting between epoch values and broken-down local or UTC time.
- `localtime`, `gmtime`, `strptime`, `ctime`, and `strftime`, for conversion, parsing, and formatting when their configuration branches are enabled.
- `tzalloc`, `tzfree`, `localtime_rz`, and `mktime_z`, for GNU time-zone objects when the extension guards and configuration permit them.
- `timegm`, for converting a broken-down UTC value to `time_t` when enabled.

In the supplied generated output, most of these blocks are guarded by false configuration expressions. They should therefore be treated as portability capabilities preserved by the generated header, not as evidence that each function is declared in every build.

## Processing Sequence

A typical consumer interaction follows this sequence:

```mermaid
sequenceDiagram
    participant Consumer as C or C++ consumer
    participant Wrapper as Generated time wrapper
    participant Native as Platform C library
    participant OS as Operating system
    Consumer->>Wrapper: Include time.h or sys/time.h
    Wrapper->>Native: Delegate with include_next
    Native-->>Wrapper: Provide platform declarations
    Wrapper->>Wrapper: Apply configured type and alias checks
    Wrapper-->>Consumer: Expose portable declarations
    Consumer->>OS: Invoke selected time API
    OS-->>Consumer: Return timeval, timespec, tm, or time_t data
```

## Portability And Safety Considerations

- **Do not edit generated files.** The file headers identify these headers as automatically generated. Changes should be made in the GNUlib generation or configuration inputs rather than directly in the output.
- **Treat fallback types as conditional.** A local definition is intended only for platforms where configuration determines that the native declaration is missing or incompatible. Duplicating the definition in consumer code can cause redefinition errors.
- **Preserve include order behavior.** The wrappers rely on `include_next` and native include guards to avoid recursive declarations. Replacing them with ordinary local includes can change which header is selected.
- **Respect C and C++ linkage.** The `_GL_EXTERN_C` and C++ alias macros prevent linkage mismatches and allow GNUlib namespaces to coexist with global system symbols.
- **Check precision explicitly.** `timeval` carries microseconds, while `timespec` carries nanoseconds. Converting between them can lose precision and should be deliberate.
- **Account for time-zone semantics.** `localtime`-style operations depend on local time-zone state, while `gmtime`-style operations use UTC. The generated header exposes declarations; it does not make those conversions timezone-independent.
- **Use safer formatting paths.** When POSIX-check diagnostics are enabled, the header warns about buffer-overflow risks associated with `asctime`, `asctime_r`, `ctime`, and `ctime_r`, recommending bounded formatting alternatives such as `strftime`.

## Source Files

The module is implemented by these generated headers in the repository:

- [`lib/sys/time.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/linux/x86_64/lib/sys/time.h)
- [`lib/time.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/linux/x86_64/lib/time.h)

Both files are generated compatibility artifacts in the Linux x86_64 GNUlib portion of the Augeas dependency tree. The sibling generated areas for filesystem metadata, locale and stream I/O, and standard library and platform types provide related portability headers, but this module is specifically responsible for time and clock interfaces.

## Summary

Time And Clock Interfaces is a portability boundary, not a runtime clock manager. Its generated `time.h` and `sys/time.h` wrappers combine native platform declarations with GNUlib guards, conditional fallback structures, C++ aliasing, compiler diagnostics, and a POSIX `time_t` conformance check. For the supplied Linux x86_64 configuration, native definitions are preferred and most replacement APIs remain disabled unless a test or portability configuration activates them.
