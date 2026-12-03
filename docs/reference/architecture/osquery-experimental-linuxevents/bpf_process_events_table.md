# Bpf Process Events Table

## Overview

The Bpf Process Events Table module is listed under the `osquery-experimental-linuxevents` module as a child of the Linux events area. The supplied core component is not a BPF process-event table implementation. It is the generated Flex scanner in `libraries/cmake/source/augeas/generated/linux/aarch64/code/lexer.c`, represented by the `YYLTYPE` location type.

This distinction is important for maintainers: the available source describes an Augeas configuration-language lexer compiled for Linux AArch64, not event capture, BPF programs, process lifecycle records, or an osquery SQL table. The documentation below therefore describes the behavior that is verifiable from the supplied component and identifies the boundary of what can be concluded about the named module.

## Module Position

The module tree places Bpf Process Events Table below `osquery-experimental-linuxevents`. Its neighboring child is `linux_events_service`. No source for either neighboring module was supplied with this request, so this document does not infer interfaces or dependencies between them.

The only supplied implementation evidence is the generated scanner listed below:

| Item | Value |
| --- | --- |
| Component | `osquery.libraries.cmake.source.augeas.generated.linux.aarch64.code.lexer::YYLTYPE` |
| Source | `libraries/cmake/source/augeas/generated/linux/aarch64/code/lexer.c` |
| Generator | Flex 2.6.4 output, generated from `lexer.l` |
| Target variant | Linux AArch64 |
| Scanner API prefix | `augl_` |
| Scanner mode | Reentrant |
| Input | A file stream or an in-memory byte buffer |
| Output | Augeas parser tokens, semantic values, and source locations |

## Architecture Overview

The supplied component is a lexical-analysis layer. It reads Augeas configuration specifications, tracks source locations, and returns tokens to a parser. It is not shown to consume kernel perf events or communicate with a BPF ring buffer.

```mermaid
flowchart LR
    Input["Configuration File or Buffer"] --> Buffer["Flex Input Buffer"]
    Buffer --> Scanner["Reentrant Augeas Scanner"]
    Scanner --> Location["YYLTYPE Source Location"]
    Scanner --> Values["YYSTYPE Semantic Values"]
    Scanner --> Tokens["Parser Tokens"]
    Tokens --> Parser["Augeas Parser"]
    Scanner --> Errors["Augeas Syntax Errors"]
```

The generated scanner combines three layers:

1. **Flex runtime** — manages scanner state, input buffers, start conditions, token text, and allocation.
2. **Augeas-specific actions** — recognize configuration-language keywords, identifiers, strings, regular expressions, comments, and punctuation.
3. **Parser integration** — writes semantic values to `yylval`, source locations to `yylloc`, and returns token constants declared by the generated parser headers.

## Component Responsibilities

### Scanner State

The scanner uses a reentrant `yyscan_t` handle. Its generated state contains the input and output streams, the active buffer stack, current token text and length, line and column counters, semantic-value storage, location storage, and user-defined state.

The scanner associates the caller-provided `struct state *` with the scanner through `yyextra`. Augeas-specific helper functions retrieve that state and its `struct info` object. This allows lexer actions to access the filename and error destination without relying on process-global scanner variables.

### Source Locations

`YYLTYPE` is defined as an alias for `struct info`, and the scanner updates the location object as input is consumed. The generated code uses these operations:

- `LOCATION_STEP` moves the first cursor to the previous last cursor.
- `LOCATION_LINES` advances the last line and resets the last column.
- `loc_update` scans a matched token and advances the location for embedded newline characters.
- `YY_USER_ACTION` attaches the current filename and error object to each token location.

The location data is used when reporting unexpected characters and unterminated comments. This makes lexer failures actionable by identifying the source file, line, and column.

### Semantic Values

Token-specific values are written to `yylval` before a token is returned:

- Quoted strings become `DQUOTED` tokens with an unescaped string value.
- Regular expressions become `REGEXP` tokens with a normalized pattern and a case-sensitivity flag.
- Quoted, lowercase, and uppercase identifiers become `QIDENT`, `LIDENT`, and `UIDENT` tokens with copied text.
- Keywords and punctuation return parser token constants without an additional semantic value.

The scanner relies on `unescape`, `regexp_c_locale`, and constants such as `STR_ESCAPES` and `RX_ESCAPES`, which are declared by the Augeas headers included by the generated source.

## Tokenization Flow

The scanner is driven by `yylex`, renamed through macros to the `augl_` namespace where necessary. Flex builds a deterministic state machine from the lexical rules and selects an action for each longest matching input sequence.

```mermaid
flowchart TD
    Start["Start Lexical Scan"] --> Match["Match Longest Input Pattern"]
    Match --> Classification{"Token Class?"}
    Classification -->|"Whitespace or Comment"| Skip["Update Location and Skip"]
    Classification -->|"Keyword"| Keyword["Return Keyword Token"]
    Classification -->|"Identifier"| Identifier["Copy Text and Return Identifier"]
    Classification -->|"Quoted String"| String["Unescape Value and Return DQUOTED"]
    Classification -->|"Regular Expression"| Regexp["Normalize Pattern and Return REGEXP"]
    Classification -->|"Punctuation"| Punctuation["Return Character Token"]
    Classification -->|"Unexpected Character"| Error["Report Syntax Error"]
    Skip --> More["Scan More Input"]
    Keyword --> Parser["Augeas Parser"]
    Identifier --> Parser
    String --> Parser
    Regexp --> Parser
    Punctuation --> Parser
    Error --> More
    More --> Match
```

## Recognized Language Elements

The visible scanner actions recognize the following categories.

### Keywords

The scanner returns dedicated tokens for:

- `module`
- `let rec`
- `let`
- `string`
- `regexp`
- `lens`
- `in`
- `autoload`
- `test`
- `get`
- `put`
- `after`

The `let rec` rule backs up one character when required so that the scanner preserves the correct boundary for subsequent matching.

### Identifiers

Three identifier classes are returned:

- `QIDENT` for quoted identifiers
- `LIDENT` for lowercase identifiers
- `UIDENT` for uppercase identifiers

Each identifier is copied with `strndup` before being stored in the semantic value. The parser therefore receives a NUL-terminated string independent of the scanner's internal input buffer.

### Strings And Regular Expressions

Double-quoted strings are unescaped from the contents between the delimiters and returned as `DQUOTED`.

Regular expressions are converted through `regexp_literal`. That helper unescapes the matched text using `RX_ESCAPES`, computes its length, and passes the value through `regexp_c_locale`. The result is returned as a `REGEXP` value with a `nocase` flag indicating whether the source used the case-insensitive form.

### Comments

The scanner has two start conditions: `INITIAL` and `COMMENT`. When it sees the opening comment marker, it stores a comment depth of one in the scanner's extra state and enters `COMMENT` mode.

Nested comment openers increase the depth. Comment closers decrease it, and the scanner returns to `INITIAL` when the depth reaches zero. Comment content is discarded. If end-of-file is reached while in `COMMENT`, the scanner reports a missing closing delimiter before terminating.

### Punctuation And Invalid Input

A general single-character rule returns punctuation directly to the parser. An explicit unexpected-character action reports `AUG_ESYNTAX` with the filename, line, column, and offending character. A Flex scanner jam is treated as fatal through `YY_FATAL_ERROR`.

## Scanner Lifecycle

The Augeas-specific lifecycle is implemented by three helper functions.

```mermaid
sequenceDiagram
    participant Caller
    participant Init as Augeas Init Helper
    participant Flex as Flex Scanner
    participant Parser
    participant Close as Augeas Close Helper

    Caller->>Init: Provide struct state
    Init->>Init: Open state.info.filename
    Init->>Flex: Create reentrant scanner
    Init->>Flex: Attach state as yyextra
    Init->>Flex: Attach file stream as yyin
    Caller->>Flex: Request next token
    Flex->>Parser: Return token, value, and location
    Parser->>Flex: Request more tokens
    Flex->>Close: Handle end of input
    Close->>Flex: Close yyin and clear stream
```

### Initialization

`augl_init_lexer` obtains the filename from `state->info`, opens it for reading, initializes the reentrant scanner, stores the caller's state in `yyextra`, and assigns the opened stream as scanner input. Any failure closes the file when necessary and returns `-1`.

### Scanning

The caller supplies semantic-value and location objects to `yylex`. The scanner populates them and returns one token at a time. The scanner lazily creates an input buffer and initializes line and column tracking when scanning begins.

### Shutdown

At end-of-file, `augl_close_lexer` retrieves the input stream, closes it when non-null, and clears the scanner's input stream. The generated `yylex_destroy` routine releases buffer states, buffer-stack memory, start-condition memory, and the scanner object itself.

## Buffer Management

The generated Flex runtime supports several input modes:

- `yy_create_buffer` reads from a `FILE *` stream.
- `yy_scan_string` scans a NUL-terminated string by copying it into a managed buffer.
- `yy_scan_bytes` scans an explicit byte range, including data that may contain NUL bytes.
- `yy_scan_buffer` scans caller-owned storage that already contains two end-of-buffer characters.
- `yy_switch_to_buffer`, `yypush_buffer_state`, and `yypop_buffer_state` switch or stack input sources.
- `yyrestart` reinitializes the current buffer for another file stream.

The default buffer size is 16 KiB on the target shown by the generated source, with an 8 KiB read size. Buffers grow when a token or input sequence does not fit. Allocation failures terminate through the generated fatal-error path.

## Error Handling

Errors fall into three observable categories:

| Condition | Behavior |
| --- | --- |
| Input file cannot be opened | Initialization returns `-1` |
| Unexpected character | Reports `AUG_ESYNTAX` with source context and continues scanning |
| Unterminated nested comment | Reports `AUG_ESYNTAX` for missing `*)`, closes the scanner input, and terminates scanning |
| Scanner allocation failure or scanner jam | Prints a fatal message and exits with `YY_EXIT_FAILURE` |

The generated code does not show recovery into a process-event pipeline. Error propagation beyond the lexer is owned by the Augeas parser and its caller, neither of which is included in the supplied component.

## Relationship To The Named Bpf Module

The module name suggests a Linux process-event table backed by BPF. The supplied component does not establish that behavior. Specifically, it contains no visible:

- BPF program loading or attachment;
- tracepoint, kprobe, or perf-buffer handling;
- process event record definition;
- event queue or ring-buffer polling;
- SQL table registration;
- process start, exit, exec, fork, or credential event mapping;
- Linux-events service call site.

Consequently, this component should be treated as generated build input associated with the repository snapshot, not as evidence of the runtime design of a Bpf Process Events Table. The actual table implementation would require the source components under the Linux events module or additional generated-code inputs.

## Build And Maintenance Notes

The file is generated Flex output. Changes to scanner rules should be made in the corresponding `lexer.l` source and regenerated rather than edited directly in `lexer.c`. The generated source includes `syntax.h`, `errcode.h`, and `parser.h`; those headers define the lexer-parser contract and must remain compatible with the generated output.

The `augl_` prefix prevents collisions between this scanner and other Flex scanners linked into the same binary. The reentrant design also permits scanner state to be passed explicitly instead of relying on global lexer variables.

When diagnosing a change, verify all of the following:

1. The generated lexer and parser headers were produced from compatible inputs.
2. Location updates still account for multiline strings, regular expressions, and comments.
3. Nested comment depth returns to zero before normal scanning resumes.
4. Every allocated semantic string has a matching owner in the parser or its cleanup path.
5. File streams and scanner buffers are released on both normal end-of-file and initialization failure.
6. The Linux AArch64 generated variant remains consistent with the source lexer and other platform variants.

## Verified Scope

This document is based only on the supplied `YYLTYPE` component and its generated source content. No additional BPF, process-event, SQL-table, or Linux-events-service component was supplied. Claims about those areas are intentionally limited to the absence of evidence in the provided source, rather than treated as proof that the broader repository does not implement them.
