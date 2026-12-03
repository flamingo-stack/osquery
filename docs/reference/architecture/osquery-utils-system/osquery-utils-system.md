# Osquery Utils System

## Purpose

The Osquery Utils System module provides portable operating-system helpers for host identity, time conversion, formatted time output, and system uptime. It presents a small, stable C++ interface while selecting platform-specific implementations for POSIX systems, macOS, Linux, and Windows.

The module is an internal utility layer rather than a standalone service. Higher-level osquery components can use it without directly depending on platform headers or platform-specific time APIs.

## Scope and Responsibilities

The Osquery Utils System module contains four closely related responsibilities:

- **Host identity on POSIX:** obtains the local hostname and attempts to resolve its canonical fully qualified domain name.
- **Time representation:** converts `struct tm` values to text and converts calendar values to Unix epoch seconds.
- **Current time:** supplies the current Unix time and a human-readable current-time representation through the public time interface.
- **System uptime:** reports elapsed seconds since boot using the native mechanism of the target operating system.
- **Windows portability:** supplies Windows declarations and compatibility shims needed by shared osquery code, including reentrant time conversion declarations and signal aliases.

The supplied component inventory identifies platform and generated-library types such as `addrinfo`, `tm`, and `timeval`. These are boundary types used by the implementations; the behavioral API is declared primarily in the system time and uptime headers.

## Architecture Overview

The module is organized around shared declarations and platform implementations. Shared callers include the portable time interface, while compilation selects POSIX or Windows source files as appropriate. Uptime has platform branches in a common implementation and delegates to native operating-system facilities.

```mermaid
flowchart TD
    Callers["Osquery callers"] --> TimeApi["Shared time API"]
    Callers --> UptimeApi["Uptime API"]
    Callers --> HostApi["POSIX host identity helpers"]
    TimeApi --> PosixTime["POSIX time implementation"]
    TimeApi --> WindowsTime["Windows time implementation"]
    UptimeApi --> UptimeImpl["Platform uptime implementation"]
    HostApi --> PosixResolver["POSIX hostname and resolver APIs"]
    PosixTime --> PosixClock["POSIX C time APIs"]
    WindowsTime --> WindowsClock["Windows time APIs"]
    UptimeImpl --> DarwinBoot["macOS boot-time API"]
    UptimeImpl --> LinuxInfo["Linux system-info API"]
    UptimeImpl --> WindowsTicks["Windows tick-count API"]
```

## Public Interfaces

### Time Interface

The shared header `osquery/utils/system/time.h` declares the module's time functions:

- `platformAsctime(const struct tm*)` converts a time structure to an ASCII string using the platform-safe implementation.
- `toUnixTime(const struct tm*)` converts a calendar time to Unix epoch seconds.
- `getUnixTime()` returns the current Unix epoch time in seconds.
- `toAsciiTime(const struct tm*)` formats an already prepared time structure.
- `toAsciiTimeUTC(const struct tm*)` converts a local calendar value through epoch time and formats the UTC result.
- `getAsciiTime()` formats the current time for human-readable output.

The interface uses `uint64_t` for Unix-time results and `std::string` for formatted values. The implementation-specific `platformAsctime` function accepts a null pointer and returns an empty string when no time structure is supplied.

### Host Identity Interface

The POSIX system implementation provides:

- `getHostname()`, which allocates a 256-byte buffer, calls `gethostname`, trims the resulting string, and returns it.
- `getFqdn()`, which starts with the hostname and calls `getaddrinfo` with `AI_CANONNAME` to obtain a canonical name when resolution succeeds.

The resolver result is released with `freeaddrinfo`. If resolution fails or produces no canonical name, the original hostname is returned.

### Uptime Interface

The uptime implementation exposes `getUptime()`, returning elapsed seconds as a `long`. It returns `-1` when the platform-specific query fails or when no supported platform branch is selected.

## Component Responsibilities

### POSIX Host Identity

The file [posix/system.cpp](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/posix/system.cpp) implements host naming behavior for POSIX targets. `addrinfo` is the key platform boundary type used by canonical-name lookup.

The hostname path deliberately reserves 256 bytes: POSIX defines a maximum hostname length of 255 bytes, while the call also needs room for the null terminator. The returned buffer is converted to a C++ string and trimmed before it is exposed.

The FQDN path is best-effort. It does not treat resolver failure as fatal and safely frees the resolver result whenever one is returned.

### POSIX Time Formatting

The file [posix/time.cpp](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/posix/time.cpp) implements `platformAsctime` with `asctime_r`. It uses a 32-byte local buffer, which is larger than the documented minimum output size, and returns an empty string for a null input pointer.

The `tm` component represents the platform calendar-time structure passed across the shared interface. The reentrant function avoids use of the process-global buffer associated with the non-reentrant `asctime` API.

### Shared Time Contract

The header [time.h](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/time.h) is the portability boundary for time behavior. It keeps callers independent of whether the target uses POSIX or Windows formatting and clock functions.

The documented ASCII format is the conventional form `Wed Sep 21 10:27:52 2011`. UTC conversion is expressed as a separate operation so callers can distinguish formatting of an already UTC value from conversion of a local value.

### Platform Uptime

The file [uptime.cpp](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/uptime.cpp) selects a native uptime strategy:

| Platform | Native mechanism | Result calculation |
| --- | --- | --- |
| macOS | `sysctl` with `KERN_BOOTTIME` | Current wall-clock seconds minus boot timestamp |
| Linux | `sysinfo` | Native `uptime` field |
| Windows | `GetTickCount64` | Milliseconds since boot divided by 1,000 |
| Unsupported build | None | `-1` |

On macOS, a failed `sysctl` call returns `-1`. On Linux, a nonzero `sysinfo` result returns `-1`. Windows converts the monotonic tick count to seconds and avoids dependence on wall-clock adjustments.

### Windows Compatibility Layer

The header [windows/system.h](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/windows/system.h) centralizes Windows setup and compatibility declarations. It includes the Windows SDK headers with consistent macro configuration, defines POSIX-like signal aliases used by shared osquery code, and supplies a Windows-compatible `pid_t` alias.

It also declares `gmtime_r` and `localtime_r` wrappers for Windows. These declarations allow common code to use reentrant naming even though the Microsoft APIs have different names and parameter ordering.

### Windows Time Formatting

The file [windows/time.cpp](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/windows/time.cpp) implements `platformAsctime` with `asctime_s`. It allocates a 256-byte buffer, checks the secure CRT status code, removes the trailing newline, and returns an empty string when formatting fails.

This implementation has the same caller-facing contract as the POSIX implementation while using the Windows-specific safe formatting API.

## Data and Control Flow

### Hostname and FQDN Resolution

```mermaid
flowchart LR
    Start["Request host identity"] --> Hostname["Call gethostname"]
    Hostname --> Trim["Trim hostname text"]
    Trim --> Fqdn["Call getaddrinfo with canonical-name flag"]
    Fqdn --> Decision{{"Canonical name available?"}}
    Decision -->|"Yes"| Canonical["Use canonical name"]
    Decision -->|"No"| Original["Keep hostname"]
    Canonical --> Release["Release resolver result"]
    Original --> Release
    Release --> Return["Return host identity"]
```

The resolution path is intentionally tolerant of DNS or local resolver problems. A caller still receives the trimmed hostname when canonicalization cannot be completed.

### Time Formatting

```mermaid
flowchart TD
    Input["struct tm input"] --> NullCheck{{"Input is null?"}}
    NullCheck -->|"Yes"| Empty["Return empty string"]
    NullCheck -->|"No"| Platform["Select platform formatter"]
    Platform --> PosixFormat["POSIX asctime_r"]
    Platform --> WindowsFormat["Windows asctime_s"]
    PosixFormat --> Text["Return formatted text"]
    WindowsFormat --> Status{{"Formatting succeeded?"}}
    Status -->|"Yes"| Strip["Remove trailing newline"]
    Status -->|"No"| Empty
    Strip --> Text
```

### Uptime Retrieval

```mermaid
flowchart TD
    Request["Request uptime"] --> Platform{{"Target platform?"}}
    Platform -->|"macOS"| Boot["Read KERN_BOOTTIME"]
    Boot --> BootStatus{{"sysctl succeeded?"}}
    BootStatus -->|"No"| Failure["Return -1"]
    BootStatus -->|"Yes"| MacResult["Subtract boot time from current time"]
    Platform -->|"Linux"| Sysinfo["Read sysinfo uptime"]
    Sysinfo --> SysinfoStatus{{"sysinfo succeeded?"}}
    SysinfoStatus -->|"No"| Failure
    SysinfoStatus -->|"Yes"| LinuxResult["Return native uptime"]
    Platform -->|"Windows"| Ticks["Read GetTickCount64"]
    Ticks --> WindowsResult["Convert milliseconds to seconds"]
    Platform -->|"Other"| Failure
```

## Platform Behavior and Edge Cases

### Host Identity

- `getHostname` does not expose the return status of `gethostname`; callers receive the contents of the initialized buffer after trimming.
- `getFqdn` falls back to the hostname when `getaddrinfo` fails, returns no result, or provides no canonical name.
- Resolver resources are released on the success path and on any path that returns a non-null result.

### Time Formatting

- Null `struct tm` input produces an empty string in the platform formatter.
- POSIX formatting uses a caller-local buffer and the reentrant API.
- Windows formatting checks the secure CRT return code before constructing a string.
- Windows output removes the newline emitted by `asctime_s`; the POSIX implementation returns the platform formatter's result directly.

### Unix Time

The shared declarations specify unsigned 64-bit results for epoch time. Callers should provide a valid, correctly initialized `struct tm` and should preserve the intended timezone semantics when calling the conversion and UTC-formatting helpers.

### Uptime

Uptime is measured differently across operating systems. Linux and Windows use boot-relative system counters, while macOS derives uptime from the boot timestamp and current wall-clock time. A return value of `-1` indicates that the platform query failed or that the build target has no supported implementation.

## Build and Portability Considerations

The Windows compatibility header requires `NTDDI_VERSION` and `_WIN32_WINNT` to be defined by the build configuration. It also sets Windows header macros centrally to reduce include-order and macro conflicts.

The implementation relies on compile-time platform branches. In particular, the uptime source checks macOS, Linux, and Windows macros, while POSIX hostname and time sources include the operating-system networking and time headers needed by their targets.

## Relationship to the Osquery System

The Osquery Utils System module is a foundational utility boundary. It supplies normalized values that can be consumed by broader osquery areas such as core system state, tables, logging, scheduling, and platform integrations. The module itself does not register SQL tables, own persistent state, manage queries, or publish events.

The module tree records the implementation types separately for platform variants, including generated `tm`, `timeval`, and `addrinfo` representations. Those entries describe compilation and ABI boundaries rather than additional public services.

## Maintenance Guidance

When changing this module:

1. Preserve the shared contracts in [time.h](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/time.h).
2. Keep platform-specific system calls behind the existing platform implementation boundaries.
3. Preserve safe resource handling for resolver results and safe formatting behavior for time strings.
4. Maintain consistent empty-string and `-1` failure behavior unless all callers are updated.
5. Validate changes on each supported operating-system family because clock, resolver, and compatibility semantics differ across platforms.

## Source Files

- [POSIX system helpers](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/posix/system.cpp)
- [POSIX time helpers](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/posix/time.cpp)
- [Shared time interface](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/time.h)
- [Cross-platform uptime helper](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/uptime.cpp)
- [Windows system compatibility header](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/windows/system.h)
- [Windows time helpers](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/system/windows/time.cpp)
