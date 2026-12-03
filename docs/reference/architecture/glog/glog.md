# Glog

Glog is the bundled, cross-platform Google Logging interface used by osquery's C++ components. In this repository it is represented by generated copies of `glog/logging.h` for Linux, macOS, and Windows on both AArch64 and x86_64 targets.

The header provides the public logging contract rather than a standalone osquery service. It defines stream-style logging, severity filtering, assertions, periodic logging, error-aware logging, custom sinks, logger replacement, log routing, and failure diagnostics. The generated variants preserve the same API while adapting platform details such as integer typedefs, atomic or interlocked counters, DLL annotations, and fatal termination declarations.

## Scope and Platform Variants

The Glog module contains six generated platform and architecture variants:

| Platform | AArch64 | x86_64 | Notable configuration |
| --- | --- | --- | --- |
| Linux | `libraries/cmake/source/glog/generated/linux/aarch64/public/glog/logging.h` | `libraries/cmake/source/glog/generated/linux/x86_64/public/glog/logging.h` | POSIX headers and compiler atomic builtins or C++11 atomics |
| macOS | `libraries/cmake/source/glog/generated/macos/aarch64/public/glog/logging.h` | `libraries/cmake/source/glog/generated/macos/x86_64/public/glog/logging.h` | POSIX headers and the same logging surface as Linux |
| Windows | `libraries/cmake/source/glog/generated/windows/aarch64/public/glog/logging.h` | `libraries/cmake/source/glog/generated/windows/x86_64/public/glog/logging.h` | Windows integer definitions, DLL imports, and interlocked counter operations |

The supplied component inventory identifies the same logical declarations in each generated file: `CheckOpString`, `CrashReason`, `DummyClassToDefineOperator`, `LogMessageData`, `LogMessageInfo`, `LogMessageTime`, and `tm`. Some are conditional or forward-declared implementation details, so the inventory should not be interpreted as saying that every declaration has identical linkage on every target.

## Architecture Overview

Glog has a macro-facing layer, a message-construction layer, and a destination layer. Applications normally use the macros; those macros create a `google::LogMessage`, stream text into it, and dispatch the completed message when the temporary object is destroyed.

```mermaid
flowchart LR
    Caller["osquery C++ caller"] --> Macros["LOG, CHECK, VLOG, PLOG macros"]
    Macros --> Message["google::LogMessage"]
    Message --> Severity["Severity and filtering"]
    Severity --> Files["File loggers"]
    Severity --> Stderr["stderr"]
    Severity --> Syslog["syslog path"]
    Severity --> Sink["LogSink consumers"]
    Message --> Capture["String or vector capture"]
    Message --> Failure["Fatal and signal diagnostics"]
```

### Header and Build Integration

Each generated header includes the standard C and C++ facilities needed for formatting, time handling, streams, strings, vectors, and error reporting. It also includes the generated Glog export declarations and the Gflags declarations used by runtime logging flags. The target-specific preprocessor branches select:

- POSIX `unistd.h` availability. Windows variants do not include it.
- Fixed-width integer aliases in the `google` namespace.
- DLL import annotations on Windows.
- C++11 atomics when available, Windows interlocked operations on Windows, and compiler builtins as a fallback.
- Compiler-specific fatal function declarations and termination behavior.

The generated files are public headers. Their implementation symbols are expected to be supplied by the corresponding Glog library built by the CMake dependency configuration.

## Logging API

### Severity Levels

The supported severity levels are `INFO`, `WARNING`, `ERROR`, and `FATAL`. `DFATAL` is fatal in debug builds and error-level in normal builds. A fatal message is flushed and terminates the process.

Messages can be filtered in two places:

1. `GOOGLE_STRIP_LOG` can compile lower-severity logging statements away when the threshold is known at build time.
2. Runtime flags such as `minloglevel`, `v`, and `vmodule` control what is emitted after the code has been compiled.

A message at a higher severity is also written to lower-severity log files. For example, a fatal message is included in fatal, error, warning, and informational destinations when those destinations are enabled.

### Stream-Style Logging

The normal interface is a C++ stream expression. The macro records the source file and line number and returns a stream that accepts standard insertion operators.

```cpp
LOG(INFO) << "Started osquery worker";
LOG(WARNING) << "Retrying request " << retry_count;
LOG(ERROR) << "Unable to open " << path;
```

`LogMessage` owns the message buffer and dispatches it when the logging expression completes. Its `LogStream` carries the optional occurrence counter used by periodic logging macros.

### Conditional and Periodic Logging

The header defines the following families:

- `LOG_IF` and `SYSLOG_IF` emit only when a condition is true.
- `LOG_EVERY_N`, `SYSLOG_EVERY_N`, and `PLOG_EVERY_N` emit on periodic occurrences.
- `LOG_FIRST_N` emits only for the first N occurrences.
- `VLOG`, `VLOG_IF`, `VLOG_EVERY_N`, and `VLOG_IF_EVERY_N` emit informational messages controlled by verbose flags.
- `DLOG` and `DCHECK` provide debug-only logging and checks. In non-debug builds, their work is compiled away or reduced to no-ops.

The special `google::COUNTER` value can be streamed from occurrence-based macros. Counter state is implemented with the best available target-specific synchronization mechanism.

### Checks and Assertions

`CHECK` always evaluates its condition and logs a fatal failure when it is false. Relational checks include `CHECK_EQ`, `CHECK_NE`, `CHECK_LE`, `CHECK_LT`, `CHECK_GE`, and `CHECK_GT`. String, pointer, array-bound, approximate-floating-point, and null checks are also provided.

`CheckOpString` is the small adapter used when a comparison fails. The comparison helpers construct a diagnostic in the form of an expression and its two values. `CheckOpMessageBuilder` performs the stream formatting, while `MakeCheckOpValueString` provides printable representations for ordinary values and special character types.

`DummyClassToDefineOperator` supplies an operator insertion declaration so user-defined values can participate in check diagnostics without requiring a concrete value instance from the macro expansion.

```cpp
CHECK(connection != nullptr) << "Connection is required";
CHECK_EQ(actual_rows, expected_rows);
CHECK_STREQ(config_name, "default");
DCHECK_GT(buffer_size, 0);
```

### Error-Aware Logging

`PLOG` and `PLOG_IF` append a description of the current `errno`. `PCHECK` and `CHECK_ERR` use the same behavior for failed system calls. `ErrnoLogMessage` preserves the error context and adds the platform error text when the temporary message is destroyed.

The `StrError` function offers a thread-safe string representation of a POSIX error code. `posix_strerror_r` remains available as a compatibility wrapper but is marked deprecated in the header comments.

## Message Construction and Routing

### LogMessage

`LogMessage` is the central runtime object. Its public constructors support:

- Ordinary severity logging.
- Explicit send methods for normal logs or syslog plus normal logs.
- Delivery to a `LogSink` with or without normal file logging.
- Copying a message to a `std::string` or a vector of strings.
- Construction from a failed check expression.

`Flush` is idempotent for a message. `SendToLog`, `SendToSyslogAndLog`, and the private sink and capture methods select the final destination. The class also maintains per-severity message counts through `num_messages`.

`LogMessageFatal` is the fatal specialization. `ErrnoLogMessage` is the error-context specialization. `LogMessageVoidify` makes conditional stream macros syntactically safe without producing unused-expression warnings. `NullStream` and `NullStreamFatal` support compiled-out logging paths.

### Destinations and Sinks

The public destination API allows applications to:

- Set a base filename per severity with `SetLogDestination`.
- Configure latest-file symlink names with `SetLogSymlink`.
- Add a filename extension with `SetLogFilenameExtension`.
- Route selected severities to stderr with `SetStderrLogging`.
- Route all messages to stderr with `LogToStderr`.
- Register and remove thread-safe `LogSink` consumers.
- Flush log files with `FlushLogFiles` or the unsafe catastrophic-failure variant.
- Query logging directories and existing temporary directories.

A `LogSink` receives severity, file paths, source line, timestamp, message bytes, and microseconds. Its `send` implementation must be thread-safe and must not call `LOG` or `CHECK` while the Glog logging mutex is held. `WaitTillSent` can be overridden when a sink queues work to another thread.

```mermaid
flowchart TD
    Start["Logging expression completes"] --> Format["LogMessage formats prefix and body"]
    Format --> Filter{{"Passes severity filter?"}}
    Filter -->|"no"| Discard["Discard or use NullStream"]
    Filter -->|"yes"| Dispatch["Dispatch message"]
    Dispatch --> File["Severity logger"]
    Dispatch --> Console["stderr when configured"]
    Dispatch --> Custom["Registered LogSink"]
    Dispatch --> Capture["String or vector capture"]
    Dispatch --> Fatal{{"Fatal severity?"}}
    Fatal -->|"yes"| Flush["Flush and fail"]
    Fatal -->|"no"| Complete["Return to caller"]
```

### Logger Interface

The `google::base::Logger` interface is the lower-level destination abstraction. A logger writes already-formatted message bytes, flushes buffered data, and reports an approximate log size. `GetLogger` and `SetLogger` select a logger for a severity level. Ownership transfers to the logging module when a logger is installed.

## Log Format and Configuration

The default prefix contains a severity character, date and time, microseconds, thread identifier, source file, source line, and message. The generated header exposes flags for controlling this behavior:

| Flag | Purpose |
| --- | --- |
| `logtostderr` | Send messages to stderr instead of log files |
| `alsologtostderr` | Send messages to stderr in addition to files |
| `stderrthreshold` | Mirror messages at or above a severity to stderr |
| `colorlogtostderr` | Color stderr output when supported |
| `log_prefix` | Enable or disable the standard prefix |
| `logbuflevel` and `logbufsecs` | Control buffering and buffer duration |
| `minloglevel` | Suppress messages below a runtime severity threshold |
| `log_dir` | Select the log directory |
| `log_link` | Select the directory for additional log links |
| `timestamp_in_logfile_name` | Include timestamps in log filenames |
| `max_log_size` | Limit log file size |
| `stop_logging_if_full_disk` | Stop disk logging when the disk is full |
| `log_utc_time` | Use UTC for log timestamps |
| `v` and `vmodule` | Configure global and module-specific verbose logging |

Applications should call `InitGoogleLogging` early, passing the process name, and call `ShutdownGoogleLogging` during orderly shutdown. The header also exposes optional failure callbacks, application fingerprints, log cleaning controls, and custom prefix support when enabled by the build.

## Failure Diagnostics

Glog supports two related failure paths:

1. `LOG(FATAL)`, `CHECK`, and fatal check variants flush the message and terminate through `LogMessageFatal` or the platform-specific fatal path.
2. `InstallFailureSignalHandler` installs handlers for common crash signals such as segmentation faults, illegal instructions, floating-point exceptions, aborts, bus errors, and termination signals. `InstallFailureWriter` can redirect the failure dump to an application-provided writer.

`CrashReason` is represented in the internal failure-reporting namespace and is used to retain fatal context. `ReprintFatalMessage` can repeat the most recent fatal message from a signal-handling path. These facilities should be initialized with care, especially before creating worker threads when complete signal-handler coverage is required.

## Platform Behavior

### Linux and macOS

The Unix-like generated headers include `unistd.h` and use POSIX types alongside fixed-width integer headers. Periodic logging can use C++11 atomics when enabled, with compiler atomic builtins as a fallback. The standard fatal declarations use the compiler's non-returning attribute.

### Windows

The Windows generated headers omit `unistd.h`, select Windows-compatible integer aliases where needed, and define `GOOGLE_GLOG_DLL_DECL` for imported symbols. Periodic counters use Windows interlocked operations when the atomic configuration is unavailable. Fatal functions and destructors use `__declspec(noreturn)`. The `LOG_SYSRESULT` macro formats Windows error results through the native system message facility.

Despite these implementation differences, the public logging macros and destination APIs are intentionally consistent across the six generated variants.

## Operational Guidance

- Initialize Glog before emitting application logs so the process name and destinations are configured.
- Prefer `LOG` for routine diagnostics, `VLOG` for high-volume troubleshooting, and `CHECK` only for invariants whose failure should terminate the process.
- Use `PLOG` or `PCHECK` immediately after operations that set `errno`; delaying the expression can lose the relevant error context.
- Use periodic macros for hot paths and repetitive event reporting rather than emitting unbounded logs.
- Treat `FATAL` and `CHECK` as process-terminating behavior in production builds.
- Keep custom sinks thread-safe and avoid recursive Glog calls from inside `send`.
- Flush explicitly before handing logs to an external collector or during controlled shutdown when buffering matters.
- Configure disk limits and `stop_logging_if_full_disk` for long-running agents.

## Component Reference

The generated `logging.h` variants expose the following inventory items across their target-specific namespaces:

- `CheckOpString`: carries a formatted failed-check string and converts to a boolean failure indicator.
- `CrashReason`: internal fatal-failure context used by diagnostic paths.
- `DummyClassToDefineOperator`: supports stream insertion declarations for check values.
- `LogMessageData`: out-of-line message state used to reduce per-message stack usage.
- `LogMessageInfo`: metadata passed to custom prefix callbacks when custom prefixes are enabled.
- `LogMessageTime`: timestamp wrapper used by custom prefix callbacks when custom prefixes are enabled.
- `tm`: the C time structure exposed through the generated component inventory and used by timestamp and sink interfaces.

The Linux, macOS, and Windows copies are generated artifacts. Changes to behavior should therefore be made in the dependency or generation configuration rather than by editing one platform copy in isolation.
