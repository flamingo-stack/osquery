# Time Compatibility

The Time Compatibility module is the generated macOS x86_64 portion of Augeas Gnulib's portable time-header layer. It normalizes access to system time declarations while protecting callers from platform-specific differences in `time.h` and `sys/time.h`.

This module is header-only and compile-time oriented. It does not implement a clock, scheduler, timestamp database, or runtime service. Its primary responsibility is to make standard time structures and declarations available through a consistent include path while preserving the host platform's definitions whenever they are already present.

## Module Scope

Time Compatibility contains five indexed declarations across two generated headers:

| Component | Header | Role |
| --- | --- | --- |
| `timeval` | [`sys/time.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/sys/time.h) | Elapsed-time and wall-clock representation with seconds and microseconds. |
| `__time_t_must_be_integral` | [`time.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/time.h) | Compile-time conformance check for the POSIX requirement that `time_t` be integral. |
| `timespec` | [`time.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/time.h) | Nanosecond-resolution time representation when supplied by the platform or enabled by Gnulib configuration. |
| `tm` | [`time.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/time.h) | Broken-down calendar-time representation supplied by the system header. |
| `tm_zone` | [`time.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/time.h) | Time-zone information associated with the platform's `struct tm` representation. |

The files are marked as generated and should not be edited directly. Changes should be made in the Gnulib or build-generation inputs that produce them.

## Architectural Role

The module sits between platform headers and Augeas code that includes portable generated headers. The generated wrappers first delegate to the operating system, then add compatibility declarations or diagnostics only when configuration enables them.

```mermaid
flowchart LR
    Platform["macOS system headers"] --> Include["Generated time headers"]
    Include --> Types["timeval, timespec, tm"]
    Include --> Check["time_t integral check"]
    Include --> Consumers["Augeas and Gnulib consumers"]
    Config["Gnulib configuration macros"] --> Include
```

## Header Responsibilities

### `sys/time.h` Wrapper

The `sys/time.h` wrapper provides a more complete system time header while avoiding recursive inclusion:

1. It recognizes common system include guards such as `_SYS_TIME_H`.
2. It uses `include_next` to reach the platform's next `sys/time.h` in the include search path.
3. It establishes `_GL_SYS_TIME_H` after the system header has been reached.
4. It supplies Gnulib C and C++ declaration helpers.
5. It conditionally provides `struct timeval` and `gettimeofday` declarations.
6. It protects against declarations from networking and selection headers when the native Windows branch is active.

For the generated macOS configuration shown here, the fallback `struct timeval` definition is disabled by `#if ! 1`. Therefore, the platform definition remains authoritative. The wrapper still retains the portability machinery so that the same generated pattern can be used across other targets.

```mermaid
flowchart TD
    Start["Include sys/time.h"] --> Guard{"System header already active?"}
    Guard -->|"yes"| Delegate["include_next sys/time.h"]
    Guard -->|"no"| Delegate
    Delegate --> Wrapper["Activate Gnulib wrapper guard"]
    Wrapper --> Fallback{"Fallback timeval enabled?"}
    Fallback -->|"no"| Native["Use platform timeval"]
    Fallback -->|"yes"| Compat["Declare compatible timeval"]
    Native --> Result["Expose time declarations"]
    Compat --> Result
```

### `time.h` Wrapper

The `time.h` wrapper provides a more-standard view of the platform header:

- It preserves partial-header requests such as `__need_time_t`, `__need_clock_t`, and `__need_timespec` by delegating directly to the system header.
- It avoids recursive inclusion when `_GL_TIME_H` is already defined.
- It includes `stddef.h` to stabilize `NULL` and size-related declarations.
- It supplies the same C and C++ aliasing and warning macros as the `sys/time.h` wrapper.
- It conditionally defines `timespec` only when the platform lacks a suitable definition.
- It checks that `time_t` is an integral type.
- It retains optional declarations for functions such as `nanosleep`, `mktime`, `localtime_r`, `gmtime_r`, `strftime`, and `timegm`, although most are disabled in this generated configuration.

The generated file uses the native platform types for the normal path. The fallback `timespec` block is disabled by `#if ! 1`, and the optional function portability blocks are guarded by configuration conditions that evaluate to inactive for this generated output.

## Core Components

### `timeval`

`timeval` models a time value as:

- `tv_sec`: whole seconds, using `time_t`.
- `tv_usec`: fractional microseconds, using `long int`.

The compatibility header contains a fallback definition, but that definition is disabled in this generated macOS variant. This avoids conflicting with the platform's `struct timeval` and allows native declarations to remain compatible with functions such as `gettimeofday`.

The wrapper also defines C++ alias support for system functions. The alias helpers can cast the system `gettimeofday` declaration when platforms expose a different second-argument type, such as `struct timezone*`, while callers expect the portable `void*` form.

### `__time_t_must_be_integral`

The `__time_t_must_be_integral` structure is a compile-time conformance probe. Its bit-field width is based on `(time_t) 1`. If `time_t` is not an integral type, the declaration becomes invalid and causes compilation to fail rather than allowing incompatible time arithmetic to proceed silently.

This check reflects the POSIX requirement that `time_t` be integral, even though the C language permits a floating-point type in some contexts. It has no runtime storage or behavior in normal use.

### `timespec`

`timespec` represents a time value with nanosecond precision:

- `tv_sec`: whole seconds.
- `tv_nsec`: fractional nanoseconds.

The generated compatibility definition is intended for systems that omit `struct timespec`, place it in an unexpected header, or use incompatible member names. In the supplied macOS x86_64 output, the fallback is disabled, so the platform declaration is used.

The same header preserves an optional `nanosleep` portability declaration. That declaration is only emitted for the configured Gnulib test path, and the supplied generated conditions do not activate it for ordinary consumers.

### `tm`

`tm` is the broken-down calendar-time structure used by standard conversion and formatting APIs. The module does not redefine it in the supplied configuration. Instead, it includes the platform `time.h` and allows the system to provide the structure and its fields.

Optional wrappers for `localtime`, `localtime_r`, `gmtime`, `gmtime_r`, `mktime`, `strftime`, and related functions are retained as portability templates. Their guards are disabled or dependent on configuration macros in this generated file.

### `tm_zone`

`tm_zone` represents the time-zone portion associated with the platform's broken-down time structure. In this generated header, it is indexed as a core component because the platform `tm` and time-zone declarations are part of the effective compatibility surface. The optional GNU `timezone_t` block references `struct tm_zone`, but that block is disabled by the generated feature conditions.

## Conditional Compilation Model

The generated headers use configuration constants extensively. The important distinction is between code that is present as a reusable portability template and code that is active in this target:

| Area | Generated condition | Effective behavior |
| --- | --- | --- |
| System delegation | `include_next` paths | Active; native headers are included. |
| Fallback `timeval` | `#if ! 1` | Disabled. |
| Fallback `timespec` | `#if ! 1` | Disabled. |
| `time_t` integral check | `#if !GNULIB_defined_struct_time_t_must_be_integral` | Active once per translation unit. |
| `nanosleep` replacement | `IN_AUGEAS_GNULIB_TESTS` | Test-only and configuration-dependent. |
| Time conversion replacements | `GNULIB_PORTCHECK` and related conditions | Usually inactive in this generated output. |
| GNU time-zone extensions | `_GNU_SOURCE` plus generated feature condition | Disabled by the supplied conditions. |
| POSIX misuse warnings | `GNULIB_POSIXCHECK` | Opt-in diagnostics. |

This arrangement keeps ordinary builds close to the host platform while retaining a portable implementation path for configurations that need it.

## Include and Processing Flow

```mermaid
sequenceDiagram
    participant Consumer as "Augeas consumer"
    participant Header as "Generated time.h"
    participant Native as "Native system header"
    participant Config as "Gnulib configuration"
    Consumer->>Header: Include time declarations
    Header->>Config: Read feature and guard macros
    Header->>Native: include_next time.h
    Native-->>Header: Provide native types and declarations
    Header->>Header: Evaluate fallback and diagnostic blocks
    Header-->>Consumer: Expose compatible time surface
```

## C and C++ Compatibility

Both wrappers duplicate Gnulib declaration helpers because generated headers must be self-contained. The helpers support three use cases:

- Declaring a replacement function with an `rpl_` prefix.
- Aliasing a system function into `GNULIB_NAMESPACE`.
- Emitting warnings when a direct system symbol is a portability hazard.

In C++, aliases are represented by wrapper objects with conversion operators to the requested function-pointer type. This permits the generated header to adapt small signature differences without requiring every consumer to know the platform-specific declaration.

The `_GL_ARG_NONNULL` macro adds compiler-level non-null annotations when supported. The `_GL_WARN_ON_USE` family emits portability warnings when the corresponding diagnostic mode is enabled.

## Safety and Portability Properties

### Include-Guard Safety

The wrappers account for recursive system-header inclusion. `sys/time.h` recognizes multiple common guard names and delegates to the next system header when necessary. `time.h` handles partial include requests and an already-active `_GL_TIME_H` guard.

### Native-Type Preservation

Fallback structures are guarded by generated feature checks and are disabled for the supplied macOS x86_64 configuration. This avoids duplicate definitions and preserves ABI compatibility with the operating system.

### Signature Adaptation

The `gettimeofday` alias path uses a C++ cast helper because some systems use a more specific second parameter than the portable declaration. The compatibility layer therefore normalizes the visible signature without requiring a source-level change in consumers.

### Compile-Time Validation

The integral `time_t` probe catches an unsupported representation during compilation. It does not perform a runtime check and does not change the size or value of ordinary timestamps.

## Build and Maintenance Guidance

- Treat both files as generated artifacts; do not edit them manually.
- Preserve the generated include guards and `include_next` behavior when updating the generation inputs.
- When changing feature probes, verify both native-header inclusion and fallback-type behavior.
- Test C and C++ consumers because the alias and warning helpers have language-specific branches.
- Test configurations with and without `GNULIB_POSIXCHECK` and `GNULIB_NAMESPACE` when changing declaration helpers.
- Confirm that changes do not introduce duplicate definitions of `timeval`, `timespec`, or platform `tm` fields.

## Limitations

The supplied core components describe declarations and compatibility checks, not the callers that use them. No runtime time conversion or scheduling algorithm is implemented in this module. Function wrappers such as `mktime` and `gmtime_r` appear as dormant portability templates in the generated header, but they should not be documented as active replacements unless the relevant build configuration enables them.

## Related Module Context

Time Compatibility is a child of the macOS x86_64 Augeas Gnulib generated headers. The neighboring generated compatibility areas cover locale and standard-library declarations, and filesystem metadata declarations. They follow the same model: delegate to the native header first, then add narrowly guarded portability definitions and diagnostics.

## Source Files

- [`lib/sys/time.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/sys/time.h)
- [`lib/time.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/time.h)
