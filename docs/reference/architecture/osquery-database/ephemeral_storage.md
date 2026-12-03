# Ephemeral Storage

## Overview

The Ephemeral Storage module is the `ephemeral_storage` child in the `osquery-database` portion of the module tree. Despite its display name, the supplied implementation is not a storage engine or a temporary-data manager. Its only documented core component is `augl_close_lexer`, a cleanup routine in the generated Augeas lexer for the Linux AArch64 build.

The routine closes the input stream owned by a reentrant Flex scanner and clears the scanner's input handle. It is used at scanner termination so that file resources do not remain open after configuration text has been consumed.

The implementation is generated C code from the Augeas lexer source and is compiled for the Linux AArch64 artifact represented by the supplied path. The same module tree also contains related Augeas and platform-specific artifacts, but no additional component code was supplied for this module.

## Scope And Evidence

This documentation is based on one core component:

| Component | Implementation | Role |
| --- | --- | --- |
| `augl_close_lexer` | `libraries/cmake/source/augeas/generated/linux/aarch64/code/lexer.c` | Closes the scanner's current input stream and clears the stream reference |

The implementation is part of a generated Flex scanner. The surrounding scanner defines initialization, tokenization, buffer management, error handling, and scanner destruction, but those routines are outside the module's supplied core-component list.

Source location: [`lexer.c`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/generated/linux/aarch64/code/lexer.c).

## Architectural Position

Ephemeral Storage sits below the generated Augeas lexer in the supplied hierarchy. Operationally, it is a small lifecycle boundary between the scanner's input resource and the scanner shutdown path. The scanner owns the `FILE` stream after initialization, and `augl_close_lexer` releases that ownership at end of input or on an unterminated comment error.

```mermaid
flowchart TD
    Build["Linux AArch64 Build"] --> Lexer["Generated Augeas Lexer"]
    Lexer --> Scanner["Reentrant Flex Scanner"]
    Scanner --> Close["augl_close_lexer"]
    Close --> Stream["FILE Input Stream"]
    Close --> State["Scanner Input Handle Cleared"]
```

The module does not expose a persistent data store, cache, database schema, or disk-retention policy. Its storage-related behavior is limited to releasing the temporary input stream used while scanning an Augeas configuration file.

## Component Design

### `augl_close_lexer`

`augl_close_lexer` accepts a pointer to the scanner handle:

```c
void augl_close_lexer(yyscan_t *scanner);
```

The supplied implementation performs three actions:

1. Obtains the scanner's current input stream through `augl_get_in`.
2. Checks whether the returned `FILE` pointer is non-null.
3. Closes the stream with `fclose` and sets the scanner input to `NULL` through `augl_set_in`.

The null check makes the cleanup operation safe when the scanner has no associated stream. Clearing the scanner state after `fclose` prevents the scanner from retaining a pointer to a closed stream and makes the cleanup state explicit.

```mermaid
flowchart LR
    Scanner["Scanner Handle"] --> GetInput["augl_get_in"]
    GetInput --> Decision{{"Input Stream Present?"}}
    Decision -->|"No"| Return["Return"]
    Decision -->|"Yes"| CloseFile["fclose"]
    CloseFile --> ClearInput["augl_set_in(NULL)"]
    ClearInput --> Return
```

## Lifecycle And Data Flow

The input stream is established by the companion initialization routine in the same generated file. `augl_init_lexer` opens the filename from the Augeas parser state, initializes the reentrant scanner, associates parser state with the scanner, and assigns the opened stream to the scanner. `augl_close_lexer` reverses the stream ownership portion of that setup.

```mermaid
sequenceDiagram
    participant Parser as "Augeas Parser"
    participant Init as "augl_init_lexer"
    participant Scanner as "Flex Scanner"
    participant File as "FILE Stream"
    participant Close as "augl_close_lexer"

    Parser->>Init: Provide parser state and scanner handle
    Init->>File: Open configuration filename
    Init->>Scanner: Initialize scanner and assign input stream
    Scanner->>Scanner: Tokenize configuration input
    Scanner->>Close: End of input or scanner error
    Close->>Scanner: Read current input stream
    Close->>File: Close stream when present
    Close->>Scanner: Clear input stream handle
```

### Normal Completion

When the scanner reaches end of input in the `INITIAL` state, the generated EOF action calls `augl_close_lexer` before terminating the scan. This ensures the file is closed as part of normal parsing completion.

### Unterminated Comment

The lexer has a `COMMENT` start condition for nested Augeas comments. If EOF is reached while that condition is active, the lexer reports a missing `*)` syntax error, calls `augl_close_lexer`, and terminates. Cleanup therefore occurs on this error path as well as on successful end of input.

```mermaid
flowchart TD
    Start["Scanner Running"] --> Match["Match Input"]
    Match --> Mode{{"Current Mode"}}
    Mode -->|"INITIAL"| InitialEof{{"End Of Input?"}}
    Mode -->|"COMMENT"| CommentEof{{"End Of Input?"}}
    InitialEof -->|"No"| Match
    InitialEof -->|"Yes"| CloseNormal["augl_close_lexer"]
    CommentEof -->|"No"| Match
    CommentEof -->|"Yes"| Report["Report Missing Comment Terminator"]
    Report --> CloseError["augl_close_lexer"]
    CloseNormal --> Terminate["Terminate Scanner"]
    CloseError --> Terminate
```

## Resource Ownership And Safety

### Ownership Boundary

`augl_init_lexer` opens the stream with `fopen` and assigns it to the scanner. The scanner therefore owns the stream for the duration of the scan. `augl_close_lexer` is the release point for that resource.

### Idempotence Characteristics

The routine only calls `fclose` when `augl_get_in` returns a non-null pointer. After a successful close, it calls `augl_set_in(NULL, scanner)`. A subsequent cleanup call observes a null stream and does not attempt a second `fclose` on the same handle.

This behavior depends on the scanner handle being valid. The routine does not validate a null `scanner` pointer before calling the generated accessor, so callers must invoke it only with an initialized scanner handle.

### Failure Behavior

The implementation does not inspect the return value from `fclose`. Its responsibility is to perform scanner cleanup rather than report close-time I/O failures. Scanner initialization failures are handled by `augl_init_lexer`, which closes the file if scanner initialization fails before ownership is fully established.

## Dependencies And Collaborating Components

The component relies on generated scanner accessors and the standard C stream API:

| Dependency | Purpose |
| --- | --- |
| `yyscan_t` | Opaque reentrant Flex scanner handle |
| `augl_get_in` | Retrieves the scanner's current `FILE` input stream |
| `augl_set_in` | Replaces the scanner's input stream reference |
| `FILE` | C standard I/O stream type |
| `fclose` | Releases the open input stream |

The lexer also interacts with parser state, token definitions, location tracking, and error reporting. Those concerns belong to the surrounding Augeas-generated scanner and parser rather than to the `augl_close_lexer` component itself.

```mermaid
flowchart LR
    Close["augl_close_lexer"] --> Get["augl_get_in"]
    Close --> CloseApi["fclose"]
    Close --> Set["augl_set_in"]
    Get --> ScannerState["Flex Scanner State"]
    Set --> ScannerState
    CloseApi --> StdIo["C Standard I/O"]
```

## Build And Platform Context

The supplied source path identifies the Linux AArch64 generated variant:

```text
libraries/cmake/source/augeas/generated/linux/aarch64/code/lexer.c
```

The module tree contains parallel Augeas artifacts for Linux and macOS on AArch64 and x86_64, as well as separate Augeas GNU libc support artifacts. Those entries indicate a multi-platform generated-code layout, but the supplied component code documents only the Linux AArch64 implementation. Behavior of the parallel variants should not be assumed identical without inspecting their generated sources.

## Operational Considerations

- The input stream is temporary scanner state, not durable application data.
- Cleanup occurs on both normal initial-state EOF and unterminated-comment EOF.
- The scanner input reference is cleared after closing the stream.
- `augl_close_lexer` does not itself destroy the Flex scanner object or its buffer stack. Scanner-object destruction remains the responsibility of the generated lifecycle code, such as `augl_lex_destroy`, when that path is used.
- A valid initialized scanner handle is required.
- Close errors are not surfaced by this routine because the `fclose` return value is ignored.

## Testing And Maintenance Guidance

Changes affecting this component should preserve the following observable behavior:

1. A scanner with an open input stream closes that stream.
2. The scanner input reference is null after cleanup.
3. A scanner with no input stream does not call `fclose`.
4. Normal EOF and unterminated-comment EOF both reach cleanup.
5. Scanner buffer and object destruction remain separate from stream cleanup.

Because the file is generated, maintenance should normally be performed in the Augeas lexer source or its build-generation inputs rather than by editing the generated C file directly. Any regenerated platform variant should be checked for the same ownership and cleanup guarantees.

## Summary

Ephemeral Storage is a narrowly scoped resource-cleanup component embedded in the generated Augeas lexer. Its core operation, `augl_close_lexer`, closes the scanner-owned configuration input stream and clears the associated scanner reference. It participates in both successful and error termination paths, providing deterministic release of transient file resources without acting as a general-purpose storage subsystem.
