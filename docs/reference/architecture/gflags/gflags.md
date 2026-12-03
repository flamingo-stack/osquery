# Gflags

Gflags is the platform-generated command-line flag subsystem used by osquery. It provides a common C++ interface for declaring typed flags, parsing process arguments, validating values, inspecting flag metadata, changing options programmatically, and producing usage or version output.

The module is represented by the same public header interface for six build targets: Linux AArch64, Linux x86_64, macOS AArch64, macOS x86_64, Windows AArch64, and Windows x86_64. The generated copies expose the same two indexed core components, `CommandLineFlagInfo` and `CompileAssert`; platform differences are represented by the generated path and build configuration rather than by a different documented API.

## Purpose and Scope

Gflags centralizes process-level configuration that must be available during startup and, where supported by the API, during runtime. Its responsibilities are:

- Defining flags of type `bool`, `int32`, `uint32`, `int64`, `uint64`, `double`, and `std::string`.
- Exporting declarations so one translation unit can define a flag and other translation units can use it.
- Registering flags with their names, help text, source file, current value, and default value.
- Parsing command-line arguments, including help and version handling.
- Validating values supplied on the command line or through programmatic setters.
- Providing metadata for diagnostics, usage output, and tooling.
- Supporting environment-backed initialization and temporary state changes in tests.

Gflags is a library component, not an osquery table or query plugin. It supplies configuration primitives consumed by higher-level osquery components such as the core flag layer and executable initialization code.

## Architecture Overview

The public header is generated once per target architecture and operating system. Each copy has the same include guard, namespace-level API, flag macros, and lifetime rules.

```mermaid
flowchart LR
    Definitions["DEFINE_* macros"] --> Registry["Flag registration"]
    Arguments["argc and argv"] --> Parser["Command-line parser"]
    Environment["Environment variables"] --> Values["Typed flag values"]
    Registry --> Values
    Parser --> Values
    Values --> Access["Direct or programmatic access"]
    Values --> Metadata["CommandLineFlagInfo"]
    Metadata --> Reporting["Usage and diagnostics"]
    Access --> Validators["Registered validators"]
    Validators --> Values
```

### Platform Matrix

| Target | Generated header |
| --- | --- |
| Linux AArch64 | `libraries/cmake/source/gflags/generated/linux/aarch64/public/gflags/gflags.h` |
| Linux x86_64 | `libraries/cmake/source/gflags/generated/linux/x86_64/public/gflags/gflags.h` |
| macOS AArch64 | `libraries/cmake/source/gflags/generated/macos/aarch64/public/gflags/gflags.h` |
| macOS x86_64 | `libraries/cmake/source/gflags/generated/macos/x86_64/public/gflags/gflags.h` |
| Windows AArch64 | `libraries/cmake/source/gflags/generated/windows/aarch64/public/gflags/gflags.h` |
| Windows x86_64 | `libraries/cmake/source/gflags/generated/windows/x86_64/public/gflags/gflags.h` |

The six generated headers are functionally parallel. The platform-specific copies allow the build to select the correct generated dependency and ABI while preserving a stable source-level contract.

## Core Components

### CommandLineFlagInfo

`CommandLineFlagInfo` is the primary metadata record for an individual flag. It contains:

- `name`: the command-line name.
- `type`: the registered type, such as `int32` or `string`.
- `description`: the help text associated with the flag.
- `current_value`: the current value serialized as text.
- `default_value`: the initial or configured default serialized as text.
- `filename`: the cleaned source filename where the flag was defined.
- `has_validator_fn`: whether a validator is registered.
- `is_default`: whether the flag has not been explicitly changed.
- `flag_ptr`: a pointer to the current storage used by the flag.

The record is used by `GetAllFlags`, `GetCommandLineFlagInfo`, `GetCommandLineFlagInfoOrDie`, `DescribeOneFlag`, and the usage-reporting functions. Metadata access is useful for diagnostics, but the header notes that enumerating all flags can be relatively slow.

### CompileAssert

`CompileAssert` is a small type used by the boolean definition machinery. The `DEFINE_bool` macro uses it with a compile-time array-size expression to ensure that the supplied default is actually a boolean rather than a value merely convertible to boolean. A second size assertion verifies that `double` and `bool` have distinct sizes for this type-checking technique.

This component has no runtime role. It converts an invalid flag declaration into a compilation failure and is repeated in every generated target header.

## Flag Definition and Declaration

A flag is defined with one of the `DEFINE_*` macros and made available elsewhere with the matching `DECLARE_*` macro from `gflags_declare.h`. Supported definition macros are:

- `DEFINE_bool`
- `DEFINE_int32`
- `DEFINE_uint32`
- `DEFINE_int64`
- `DEFINE_uint64`
- `DEFINE_double`
- `DEFINE_string`

Definition expands into storage for the current value, storage for the default value, and a `FlagRegisterer` object. Registration records the flag name, help text, defining filename, and storage addresses. The implementation also creates a `FLAGS_no<name>` companion symbol to prevent ambiguous pairs such as a flag named `logging` and another named `nologging`.

```cpp
#include "gflags/gflags.h"

DEFINE_bool(verbose, false, "Enable verbose output");
DEFINE_int32(port, 0, "Port to listen on");
DEFINE_string(config, "", "Path to the configuration file");
```

Other translation units should use declarations rather than manually writing `extern` declarations. This preserves the type encoded by the gflags declaration macros and allows the library to apply its intended checking and namespace behavior.

## Startup and Parsing Flow

Applications normally set usage and version text, parse the process arguments, and then initialize services that depend on the resulting values. `ParseCommandLineFlags` can remove recognized flags from `argv` or retain them, and returns the index of the first non-flag argument. If a flag occurs more than once, the last definition wins.

```mermaid
sequenceDiagram
    participant Main as "Application startup"
    participant Registry as "Flag registry"
    participant Parser as "Gflags parser"
    participant Report as "Help and version reporting"
    participant Services as "Osquery services"

    Main->>Registry: Register DEFINE_* flags
    Main->>Parser: SetUsageMessage and SetVersionString
    Main->>Parser: ParseCommandLineFlags
    Parser->>Registry: Resolve names and convert values
    Registry-->>Parser: Current values and validation results
    Parser->>Report: Handle help or version flags
    Parser-->>Main: First non-flag argument index
    Main->>Services: Start with parsed configuration
```

For more control, startup can call `ParseCommandLineNonHelpFlags` and later call `HandleCommandLineHelpFlags`. This permits default values to be adjusted between parsing and help reporting. Dynamically loaded code can use `AllowCommandLineReparsing` followed by `ReparseCommandLineNonHelpFlags` so flags registered after the initial parse can be recognized.

## Validation and Programmatic Access

Validators are registered against the address of a defined flag. They run when a value is parsed from the command line or changed through `SetCommandLineOption`; they do not run for a direct assignment through a `FLAGS_*` variable. A failed validation keeps the prior value for a new setting. A failed validation of the default value causes command-line parsing to terminate with an error.

The programmatic access API provides two broad operations:

1. **Read operations**: `GetCommandLineOption`, `GetCommandLineFlagInfo`, `GetCommandLineFlagInfoOrDie`, and `GetAllFlags`.
2. **Write operations**: `SetCommandLineOption` and `SetCommandLineOptionWithMode`.

`FlagSettingMode` distinguishes replacing the current value (`SET_FLAGS_VALUE`), changing it only when it remains default (`SET_FLAG_IF_DEFAULT`), and changing the default itself (`SET_FLAGS_DEFAULT`). Programmatic access is the preferred approach when multiple threads may read or update flag state, because direct access to `FLAGS_*` storage is only thread-compatible.

## Environment and File-Based Configuration

Typed helpers read configuration from environment variables and return a caller-provided default when the variable is absent:

- `BoolFromEnv`
- `Int32FromEnv`
- `Uint32FromEnv`
- `Int64FromEnv`
- `Uint64FromEnv`
- `DoubleFromEnv`
- `StringFromEnv`

An invalid present value is treated as an error rather than silently falling back. Boolean parsing accepts the documented true forms `t`, `T`, `true`, and `1`, and false forms `f`, `F`, `false`, and `0`.

`ReadFlagsFromString` can parse flag contents held in memory. `AppendFlagsIntoFile` and `ReadFromFlagsFile` expose older file-based helpers and are marked deprecated in the header. New code should prefer the regular parser or an application-level configuration mechanism unless compatibility with an existing flags file is required.

## State Management for Tests

`FlagSaver` snapshots flag state when constructed and restores it when destroyed. The saved state includes values, defaults, whether values were explicitly set, and validator registration state. This makes it suitable for tests that temporarily alter global flags without leaking changes into subsequent tests.

The class itself is thread-safe, but its destructor writes changed flags. Concurrent direct access to those same `FLAGS_*` variables is therefore unsafe while a saved scope is being restored.

## Threading and Lifetime Rules

The header explicitly classifies operations by concurrency expectations:

- **Thread-hostile initialization**: `SetArgv`, `SetUsageMessage`, `SetVersionString`, `AllowCommandLineReparsing`, and shutdown operations should be called before worker threads are created.
- **Thread-safe access**: programmatic get and set functions, `FlagSaver`, and argument inspection after early `SetArgv` initialization are designed for concurrent use within their documented constraints.
- **Thread-compatible direct access**: reading a `FLAGS_*` value concurrently is acceptable only when no other code writes that value. Direct writes must be coordinated by the caller.
- **Shutdown**: `ShutDownCommandLineFlags` is intended only during process teardown after all flag users are quiescent. References to flags after shutdown have undefined consequences according to the header contract.

Flag definitions also account for static initialization order. Scalar flags use dedicated current and default storage, while string flags use aligned buffers and placement construction so that global constructors can access them without depending on initialization order. The associated destructor explicitly destroys those string objects during teardown.

## Reporting and Diagnostics

The reporting surface includes:

- `ShowUsageWithFlags`, which emits the complete flag usage information.
- `ShowUsageWithFlagsRestrict`, which limits output by a filename substring.
- `DescribeOneFlag`, which formats one metadata record.
- `ProgramInvocationName` and `ProgramInvocationShortName`, which expose the executable name.
- `ProgramUsage` and `VersionString`, which expose configured startup text.
- `GetArgv`, `GetArgv0`, `GetArgvs`, and `GetArgvSum`, which expose the captured invocation and a simple checksum.
- `CommandlineFlagsIntoString`, which serializes flag state for logging or diagnostics.

If `STRIP_FLAG_HELP` is enabled, help text can be replaced with the shared stripped-help value to reduce binary size or avoid retaining descriptions in the binary. This changes embedded help content, not the flag parsing contract.

## Integration Boundaries

Gflags is consumed by executable and core osquery code that needs process configuration. The module does not define osquery-specific flags in the supplied generated headers; it supplies the generic declaration, registration, storage, parsing, validation, and reporting infrastructure used by those consumers.

The generated headers include `gflags/gflags_declare.h`, which provides the declaration side of the public macro API. The implementation of parsing, reporting, registration, and storage behavior is linked from the gflags library selected by the platform build. The six generated headers should be treated as equivalent API variants rather than independent feature sets.

## Operational Guidance

1. Define each flag once and use matching typed declarations elsewhere.
2. Parse flags before starting threads or services that depend on them.
3. Register validators for values that must satisfy ranges, paths, or other invariants.
4. Prefer `GetCommandLineOption` and `SetCommandLineOption` for dynamic or cross-thread access.
5. Use `FlagSaver` when tests mutate global flag state.
6. Treat deprecated flag-file helpers as compatibility APIs.
7. Do not call `ShutDownCommandLineFlags` until the process is exiting and no flag references remain.

## Summary

Gflags gives osquery a portable, typed, and introspectable command-line configuration foundation. `CommandLineFlagInfo` exposes the registry's descriptive view, while `CompileAssert` enforces a key declaration invariant at compile time. The generated copies for Linux, macOS, and Windows keep this behavior consistent across the supported architecture targets; the main integration concerns are startup ordering, validation, safe runtime access, and controlled teardown.
