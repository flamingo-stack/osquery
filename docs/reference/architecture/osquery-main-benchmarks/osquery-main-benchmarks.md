# Osquery Main Benchmarks

The Osquery Main Benchmarks module is the executable entry point for osquery's main benchmark process. It supplies a no-op logger plugin, initializes osquery's test environment, optionally initializes Google Logging, and delegates benchmark discovery and execution to Google Benchmark.

The module is intentionally small. Its primary responsibility is to create a controlled runtime for benchmark code without sending benchmark-related log messages to a real logging destination.

## Purpose And Scope

Osquery Main Benchmarks provides the process-level bootstrap for benchmarks built around `benchmark/benchmark.h`. It does not define benchmark cases in the provided source file. Instead, it prepares the process and invokes the Google Benchmark runtime, which runs the benchmarks selected from the command line.

The module has four responsibilities:

1. Register the `NoneLoggerPlugin` under the `logger` plugin category with the name `none`.
2. Force the `logger_plugin` flag to `none` before test initialization.
3. Initialize osquery test support and Google Logging.
4. Initialize and run Google Benchmark, including command-line benchmark selection.

The implementation is located in [`osquery/main/benchmarks.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/main/benchmarks.cpp).

## Architecture Overview

The executable connects osquery test initialization with the Google Benchmark runner. The no-op logger sits at the boundary between osquery subsystems and logging, allowing the benchmark process to satisfy logger-plugin dependencies without producing logger output.

```mermaid
flowchart LR
    Args["Process Arguments"] --> Main["Benchmark Main"]
    Main --> Flag["Set logger_plugin to none"]
    Main --> TestInit["Initialize osquery test support"]
    Main --> GoogleLog["Initialize Google Logging"]
    Main --> BenchmarkInit["Initialize Google Benchmark"]
    BenchmarkInit --> BenchmarkRun["Run Selected Benchmarks"]
    Flag --> Registry["Osquery Plugin Registry"]
    Registry --> NoneLogger["NoneLoggerPlugin"]
    NoneLogger --> Silent["Discard Logger Operations"]
```

## Component Inventory

### NoneLoggerPlugin

`NoneLoggerPlugin` is a concrete `LoggerPlugin` implementation in the `osquery` namespace. It implements the four lifecycle and output operations required by the logger-plugin interface:

| Operation | Behavior |
| --- | --- |
| `setUp()` | Returns `Status(0)` and performs no setup. |
| `logString(const std::string& s)` | Returns `Status(0)` without storing or emitting the string. |
| `logStatus(const std::vector<StatusLogLine>& log)` | Returns `Status(0)` without storing or emitting status lines. |
| `init(const std::string& name, const std::vector<StatusLogLine>& log)` | Performs no initialization. |

The method parameters are intentionally unused. The implementation treats all logger calls as successful while discarding their contents.

### Plugin Registration

The registration declaration associates the class with the logger plugin category and the `none` plugin name:

```cpp
REGISTER(NoneLoggerPlugin, "logger", "none");
```

The executable then selects this plugin by assigning the logger flag before calling `initTesting()`:

```cpp
osquery::FLAGS_logger_plugin = "none";
osquery::initTesting();
```

This ordering makes the no-op logger the selected logger during test-oriented initialization.

### Benchmark Entry Point

The `main` function is the process coordinator. It receives the process argument vector, configures osquery logging behavior, initializes the benchmark library, and runs the selected benchmark set.

```mermaid
sequenceDiagram
    participant OS as Operating System
    participant Main as Benchmark Main
    participant Test as Osquery Test Support
    participant Log as Google Logging
    participant Bench as Google Benchmark
    participant Plugin as NoneLoggerPlugin
    OS->>Main: Start process with arguments
    Main->>Main: Select the none logger plugin
    Main->>Test: Initialize test environment
    Test->>Plugin: Resolve logger plugin
    Plugin-->>Test: Return successful no-op behavior
    Main->>Log: Initialize Google Logging
    Main->>Bench: Initialize with process arguments
    Bench-->>Main: Accept benchmark filters and options
    Main->>Bench: Run specified benchmarks
    Bench-->>OS: Return process status
```

## Runtime Flow

The process follows a fixed initialization order:

1. The operating system invokes `main` with `argc` and `argv`.
2. The process assigns `none` to `osquery::FLAGS_logger_plugin`.
3. `osquery::initTesting()` initializes osquery's test environment.
4. `google::InitGoogleLogging(argv[0])` initializes Google Logging using the executable name.
5. `benchmark::Initialize(&argc, &argv)` lets Google Benchmark consume and interpret benchmark command-line options.
6. `benchmark::RunSpecifiedBenchmarks()` executes the requested benchmarks.
7. `main` returns `0` after benchmark execution completes.

```mermaid
flowchart TD
    Start["Process Starts"] --> Select["Select the no-op logger"]
    Select --> InitTest["Initialize osquery test support"]
    InitTest --> InitLog["Initialize Google Logging"]
    InitLog --> InitBench["Initialize Google Benchmark"]
    InitBench --> RunBench["Run specified benchmarks"]
    RunBench --> Success["Return zero"]
```

## Logging Behavior

Osquery Main Benchmarks uses two distinct logging-related mechanisms:

- The osquery logger-plugin interface is satisfied by `NoneLoggerPlugin`.
- Google Logging is initialized globally through `google::InitGoogleLogging`.

These mechanisms serve different purposes. The registered osquery plugin prevents osquery logger calls from requiring a real output backend, while Google Logging initialization prepares the logging library used by the process and any linked benchmark code.

`NoneLoggerPlugin` does not report failures for the operations shown in the source. Every status-returning method returns `Status(0)`, and `init` has no side effects. The module therefore provides a silent, successful logging path for benchmark execution.

## Dependency Relationships

The source file includes and uses the following runtime-facing dependencies:

| Dependency | Role In This Module |
| --- | --- |
| Google Benchmark | Provides `Initialize` and `RunSpecifiedBenchmarks`, and owns benchmark selection and execution. |
| Osquery flags | Provides `FLAGS_logger_plugin`, which selects the logger plugin. |
| Osquery logger interface | Provides `LoggerPlugin`, `StatusLogLine`, and the plugin contract implemented by `NoneLoggerPlugin`. |
| Osquery registry | Provides the `REGISTER` mechanism used to expose the no-op logger plugin. |
| Osquery test utilities | Provides `initTesting()`, which prepares the osquery test environment. |
| Google Logging | Provides `InitGoogleLogging`, which initializes process-level Google Logging. |

```mermaid
flowchart TD
    Source["benchmarks.cpp"] --> GoogleBenchmark["Google Benchmark"]
    Source --> OsqueryFlags["Osquery Flags"]
    Source --> LoggerAPI["Osquery Logger Interface"]
    Source --> RegistryAPI["Osquery Registry"]
    Source --> TestUtilities["Osquery Test Utilities"]
    Source --> GoogleLogging["Google Logging"]
    GoogleBenchmark --> Execution["Benchmark Execution"]
    LoggerAPI --> NonePlugin["NoneLoggerPlugin"]
    RegistryAPI --> NonePlugin
    OsqueryFlags --> NonePlugin
    TestUtilities --> TestRuntime["Test Runtime"]
    GoogleLogging --> ProcessLogging["Process Logging Initialization"]
```

## Process State Model

The executable can be understood as a sequence of process states. The no-op logger is selected before osquery test initialization, and benchmark execution begins only after both osquery and logging initialization have completed.

```mermaid
stateDiagram-v2
    [*] --> Created
    Created --> LoggerSelected: Set logger_plugin to none
    LoggerSelected --> TestInitialized: initTesting
    TestInitialized --> LoggingInitialized: InitGoogleLogging
    LoggingInitialized --> BenchmarkInitialized: benchmark Initialize
    BenchmarkInitialized --> Running: Run specified benchmarks
    Running --> Completed: Benchmarks finish
    Completed --> [*]
```

## Integration Considerations

### Benchmark Selection

The benchmark library receives the original process arguments by reference. This allows Google Benchmark to process its supported command-line options and determine which registered benchmark cases to run. The module itself does not define filtering rules or benchmark names.

### Logger Selection Timing

The logger flag is assigned before `initTesting()` is called. This is important because test initialization may cause logger-plugin lookup or initialization. Changing the flag after test initialization could allow a different logger configuration to be selected during setup.

### Silent Output Contract

The no-op plugin discards both string messages and structured status-log lines. Benchmark code should therefore not rely on the osquery logger for observable output when launched through this executable. Benchmark results remain the responsibility of Google Benchmark.

### Return Behavior

The provided `main` function returns `0` after `RunSpecifiedBenchmarks()` returns. No explicit error handling or benchmark-result transformation is performed in this source file.

## Maintenance Notes

When changing this module, preserve the following invariants unless the benchmark execution contract is intentionally being revised:

- Keep the no-op logger registered under the `logger` category and `none` name if existing benchmark configurations depend on that selection.
- Set `FLAGS_logger_plugin` before `initTesting()`.
- Pass the process argument vector to `benchmark::Initialize` so benchmark command-line options continue to work.
- Call `benchmark::RunSpecifiedBenchmarks()` after benchmark initialization.
- Preserve the successful no-op behavior of `NoneLoggerPlugin` unless benchmarks need a real logger backend.

The module is a bootstrap layer rather than a benchmark implementation layer. New benchmark cases should be registered in the relevant benchmark source or library; this executable should remain focused on process setup and dispatch.

## Summary

Osquery Main Benchmarks provides a deterministic benchmark executable around osquery's test runtime. It registers and selects `NoneLoggerPlugin` to make osquery logging calls harmless, initializes Google Logging and Google Benchmark, and delegates benchmark selection and execution to the benchmark framework. Its small surface area is deliberate: dependencies are initialized in a predictable order, logger output is suppressed, and benchmark behavior remains owned by the benchmark library and registered benchmark implementations.
