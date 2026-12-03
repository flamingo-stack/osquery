# Libmagic

The Libmagic module provides the C interface used to inspect files, file descriptors, and in-memory data through magic-number and content-based rules. Its public header defines an opaque inspection context, configuration flags, rule-database management operations, result-format controls, diagnostics, and resource limits.

The module is represented in the supplied module tree by the `magic_set` structure from `libraries/cmake/source/libmagic/include/magic.h`. The structure is intentionally opaque: callers receive a `magic_t` handle and interact with the implementation through the functions declared by the header.

## Scope And Role

Libmagic sits at the boundary between osquery code and the embedded or installed file-identification implementation. It does not define an osquery table or query-planning abstraction in the supplied component. Instead, it exposes a reusable C API that can be configured, loaded with magic rules, and asked to classify several kinds of input.

The header supports these input paths:

- A filesystem path through `magic_file`.
- An open file descriptor through `magic_descriptor`.
- A memory region through `magic_buffer`.
- A rule database loaded from a path or from memory buffers.

Results are returned as pointers to constant character data. Error details are retrieved from the same context with `magic_error`, while a numeric error value is available through `magic_errno`.

## Architecture Overview

```mermaid
flowchart TD
    Caller["osquery caller"] --> Context["magic_t inspection context"]
    Context --> Flags["Detection and output flags"]
    Context --> Rules["Magic rule database"]
    Context --> Inspect["Inspection operations"]
    Inspect --> Path["Filesystem path"]
    Inspect --> Descriptor["Open file descriptor"]
    Inspect --> Buffer["Memory buffer"]
    Rules --> Inspect
    Inspect --> Result["Classification or MIME result"]
    Inspect --> Diagnostics["Error text and error number"]
```

### Public Components

| Component | Purpose |
| --- | --- |
| `magic_set` | Opaque implementation state for one Libmagic session. |
| `magic_t` | Handle type alias for a `magic_set` pointer. |
| `magic_open` and `magic_close` | Allocate and release a session. |
| `magic_load` and `magic_load_buffers` | Load detection rules from a path or memory. |
| `magic_file`, `magic_descriptor`, and `magic_buffer` | Inspect different input forms. |
| `magic_setflags` and `magic_getflags` | Configure and inspect session behavior. |
| `magic_error` and `magic_errno` | Retrieve diagnostic information. |
| `magic_setparam` and `magic_getparam` | Configure and inspect implementation limits. |
| `magic_compile`, `magic_check`, and `magic_list` | Compile, validate, and enumerate magic rules. |

## Context Lifecycle

A context is created before rule loading and inspection. The caller owns the lifecycle and must close the context when it is no longer needed. The header does not expose the fields of `magic_set`, so callers must not allocate, copy, or mutate the structure directly.

```mermaid
stateDiagram-v2
    [*] --> Created: magic_open
    Created --> Configured: set flags or parameters
    Configured --> Loaded: magic_load or magic_load_buffers
    Created --> Loaded: load rules
    Loaded --> Ready: rules accepted
    Ready --> Inspecting: inspect input
    Inspecting --> Ready: result returned
    Created --> Closed: magic_close
    Configured --> Closed: magic_close
    Loaded --> Closed: magic_close
    Ready --> Closed: magic_close
    Inspecting --> Closed: magic_close
    Closed --> [*]
```

A typical sequence is:

1. Call `magic_open` with a combination of `MAGIC_*` flags.
2. Optionally refine the flags with `magic_setflags` and configure resource limits with `magic_setparam`.
3. Load rules with `magic_load` or `magic_load_buffers`.
4. Call one of the inspection functions.
5. Read the returned description or MIME-related value.
6. On failure, query `magic_error` and `magic_errno`.
7. Call `magic_close` exactly once for the context.

## Inspection Paths

The three inspection functions share the same context and loaded rule set but differ in how input reaches the matcher.

```mermaid
flowchart LR
    Start["Input selection"] --> File["magic_file(path)"]
    Start --> Fd["magic_descriptor(fd)"]
    Start --> Mem["magic_buffer(data, size)"]
    File --> Match["Apply enabled checks"]
    Fd --> Match
    Mem --> Match
    Match --> Format["Format requested result"]
    Format --> Text["Description, MIME type, encoding, or extension"]
    Match --> Failure["Failure or diagnostic state"]
```

### Filesystem Paths

`magic_file` accepts a path and performs content inspection according to the active flags. `MAGIC_SYMLINK` controls whether symbolic links are followed. `MAGIC_PRESERVE_ATIME` requests restoration of the access time after inspection, and `MAGIC_ERROR` causes conditions such as a missing path to be treated as real errors.

### File Descriptors

`magic_descriptor` inspects data associated with an existing file descriptor. This path allows a caller to reuse an already-open resource and avoid reopening a path. The caller remains responsible for the descriptor lifecycle.

### Memory Buffers

`magic_buffer` inspects a caller-supplied memory region and its explicit size. The input is not represented as a path and does not require a file descriptor. The caller must keep the buffer valid for the duration of the call.

## Rule Loading And Rule Management

Libmagic can use its normal magic database or caller-provided rule data.

- `magic_getpath` resolves the configured or default magic-file path.
- `magic_load` loads rules from a filesystem location.
- `magic_load_buffers` loads one or more rule buffers supplied by the caller.
- `magic_compile` compiles a rule source into the implementation's compiled representation.
- `magic_check` validates a rule source without necessarily producing the normal inspection workflow.
- `magic_list` enumerates or reports the rules associated with a source.

The exact rule-file format is an implementation concern rather than part of the `magic_set` structure. A caller should treat successful loading as the point at which the context becomes ready for classification.

```mermaid
sequenceDiagram
    participant Client as Caller
    participant Session as Libmagic Context
    participant Database as Magic Rules
    Client->>Session: magic_open(flags)
    Client->>Session: magic_setflags or magic_setparam
    Client->>Session: magic_load(path)
    Session->>Database: Read and prepare rules
    Database-->>Session: Loaded rule set
    Session-->>Client: Success or diagnostic state
    Client->>Session: magic_buffer, magic_file, or magic_descriptor
    Session->>Database: Match enabled tests
    Database-->>Session: Matching classification
    Session-->>Client: Result string
    Client->>Session: magic_close()
```

## Detection And Output Flags

Flags are passed to `magic_open` and can be replaced or updated through `magic_setflags`. `magic_getflags` returns the current integer flag set. Multiple flags may be combined with bitwise OR.

### Output And Behavior Flags

| Flag | Effect |
| --- | --- |
| `MAGIC_NONE` | Use no optional behavior. |
| `MAGIC_DEBUG` | Enable implementation debugging. |
| `MAGIC_SYMLINK` | Follow symbolic links when inspecting paths. |
| `MAGIC_COMPRESS` | Inspect inside compressed files. |
| `MAGIC_COMPRESS_TRANSP` | Inspect compressed contents without reporting the compression layer. |
| `MAGIC_NO_COMPRESS_FORK` | Disallow decompression that requires a fork. |
| `MAGIC_DEVICES` | Inspect device contents. |
| `MAGIC_MIME_TYPE` | Return a MIME type. |
| `MAGIC_MIME_ENCODING` | Return a MIME encoding. |
| `MAGIC_MIME` | Combine MIME type and MIME encoding behavior. |
| `MAGIC_CONTINUE` | Return all matching descriptions rather than stopping at the first match. |
| `MAGIC_CHECK` | Emit rule-check warnings to standard error. |
| `MAGIC_PRESERVE_ATIME` | Restore access time after inspection. |
| `MAGIC_RAW` | Do not convert unprintable characters. |
| `MAGIC_ERROR` | Treat conditions such as `ENOENT` as real errors. |
| `MAGIC_APPLE` | Return Apple creator or type information. |
| `MAGIC_EXTENSION` | Return a slash-separated extension list. |
| `MAGIC_NODESC` | Combine extension, MIME, and Apple output modes. |

### Selective Check Suppression

The `MAGIC_NO_CHECK_*` flags disable individual built-in checks. Available controls cover compression, tar archives, soft magic entries, application type, ELF details, text, CDF, CSV, token detection, text encoding, JSON, and SIMH tape files.

`MAGIC_NO_CHECK_BUILTIN` combines the built-in-check suppression flags while intentionally leaving the soft-magic check enabled. This makes it possible to rely primarily on the supplied magic file while preserving the behavior specified by the macro definition.

For compatibility, `MAGIC_NO_CHECK_ASCII` aliases `MAGIC_NO_CHECK_TEXT`. `MAGIC_NO_CHECK_FORTRAN` and `MAGIC_NO_CHECK_TROFF` are retained as no-op compatibility definitions.

## Parameters And Resource Limits

`magic_setparam` and `magic_getparam` configure implementation limits by numeric parameter identifier. The header defines identifiers for:

- Indirection depth through `MAGIC_PARAM_INDIR_MAX`.
- Name length through `MAGIC_PARAM_NAME_MAX`.
- ELF program-header count through `MAGIC_PARAM_ELF_PHNUM_MAX`.
- ELF section-header count through `MAGIC_PARAM_ELF_SHNUM_MAX`.
- ELF note count through `MAGIC_PARAM_ELF_NOTES_MAX`.
- Regular-expression complexity through `MAGIC_PARAM_REGEX_MAX`.
- Bytes examined through `MAGIC_PARAM_BYTES_MAX`.
- Text-encoding work through `MAGIC_PARAM_ENCODING_MAX`.
- ELF section size through `MAGIC_PARAM_ELF_SHSIZE_MAX`.

The parameter value is passed as an untyped pointer. The caller and implementation must agree on the value type for the selected parameter. Because the header does not document per-parameter value types, callers should use the corresponding Libmagic implementation contract rather than guessing a type.

## Result And Error Handling

Inspection functions return `const char *`. A null result indicates that the operation did not produce a usable classification; callers should then inspect the context diagnostics.

```mermaid
flowchart TD
    Call["Invoke inspection function"] --> ResultCheck{{"Result available?"}}
    ResultCheck -->|"Yes"| Consume["Consume constant result string"]
    ResultCheck -->|"No"| ErrorText["Read magic_error(context)"]
    ErrorText --> ErrorNumber["Read magic_errno(context)"]
    ErrorNumber --> Recover["Handle failure or report it"]
```

`magic_error` returns human-readable error text associated with the context. `magic_errno` returns the numeric error value. The context-specific API means diagnostics should be read before the context is closed and, where relevant, before another operation overwrites the diagnostic state.

`magic_version` reports the implementation version. The header declares `MAGIC_VERSION` as `545`; callers that need runtime verification can compare that constant with the value returned by `magic_version`.

## API Reference

| Function | Signature Shape | Responsibility |
| --- | --- | --- |
| `magic_open` | `magic_t magic_open(int)` | Create a context with initial flags. |
| `magic_close` | `void magic_close(magic_t)` | Release context resources. |
| `magic_getpath` | `const char *magic_getpath(const char *, int)` | Resolve a magic database path. |
| `magic_file` | `const char *magic_file(magic_t, const char *)` | Inspect a filesystem path. |
| `magic_descriptor` | `const char *magic_descriptor(magic_t, int)` | Inspect an open descriptor. |
| `magic_buffer` | `const char *magic_buffer(magic_t, const void *, size_t)` | Inspect an in-memory buffer. |
| `magic_error` | `const char *magic_error(magic_t)` | Return context error text. |
| `magic_getflags` | `int magic_getflags(magic_t)` | Read active flags. |
| `magic_setflags` | `int magic_setflags(magic_t, int)` | Replace active flags. |
| `magic_version` | `int magic_version(void)` | Return implementation version. |
| `magic_load` | `int magic_load(magic_t, const char *)` | Load rules from a path. |
| `magic_load_buffers` | `int magic_load_buffers(magic_t, void **, size_t *, size_t)` | Load rules from memory buffers. |
| `magic_compile` | `int magic_compile(magic_t, const char *)` | Compile rules. |
| `magic_check` | `int magic_check(magic_t, const char *)` | Check rules. |
| `magic_list` | `int magic_list(magic_t, const char *)` | List or report rules. |
| `magic_errno` | `int magic_errno(magic_t)` | Return the context error number. |
| `magic_setparam` | `int magic_setparam(magic_t, int, const void *)` | Set a numeric parameter. |
| `magic_getparam` | `int magic_getparam(magic_t, int, void *)` | Read a numeric parameter. |

## Integration Guidance

### Session Ownership

Treat `magic_t` as an owned session handle. Keep one clear owner responsible for `magic_close`, and do not access the handle after closure. Since the underlying structure is opaque, use only the declared API for lifecycle and configuration.

### Configuration Before Inspection

Set flags and parameters before loading or inspecting data when possible. This makes the rule set and output mode explicit for the whole inspection phase and avoids surprising changes while a caller is processing results.

### Input Safety

Use `magic_buffer` for bounded data and pass the correct byte count. Use `magic_descriptor` when the caller already controls an open descriptor. Use `magic_file` only when path-based access is appropriate and the selected symlink, access-time, device, and error policies are understood.

### Diagnostics

Check integer return values from configuration and rule-management functions. When an inspection returns no result or a management operation fails, collect both the textual error from `magic_error` and the numeric value from `magic_errno` while the context remains valid.

## Build And Platform Notes

The supplied module tree identifies Libmagic as a CMake source component under `libraries/cmake/source/libmagic`. The only supplied core component is the platform-independent `magic_set` declaration in `include/magic.h`; no platform-specific Libmagic implementation files or generated variants were included in the module input. Therefore, platform packaging, rule-database location, and concrete matcher behavior are implementation and build-configuration concerns outside this header-level contract.

## Source Reference

The documented public interface is defined in [`magic.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/libmagic/include/magic.h).