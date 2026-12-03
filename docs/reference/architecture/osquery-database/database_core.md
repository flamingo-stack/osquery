# Database Core

The Database Core module is the lexer-facing portion of the `osquery-database` area represented by the supplied component set. The available implementation is a generated Flex scanner for Augeas configuration specifications, compiled for Linux on AArch64. It does not implement SQL storage or query execution in the supplied source. Instead, it converts Augeas configuration text into parser tokens, tracks source locations, manages nested comments and input buffers, and reports lexical errors.

The implementation is generated from `lexer.l` into `lexer.c`. The generated scanner is reentrant: each scan has its own `yyscan_t` state, input buffer stack, semantic-value pointer, and location-value pointer.

For the containing module, see [Osquery Database](osquery-database.md).

## Scope and Responsibilities

Database Core has five observable responsibilities:

1. **Scanner initialization** — Opens the filename stored in the Augeas parser state and creates a reentrant scanner.
2. **Tokenization** — Recognizes Augeas keywords, identifiers, quoted strings, regular expressions, arrows, and punctuation.
3. **Source tracking** — Updates line and column information and associates locations with the current filename.
4. **Comment and error handling** — Supports nested block comments and reports unexpected characters or unterminated comments.
5. **Input lifecycle management** — Provides Flex buffer creation, switching, scanning, EOF handling, allocation, and cleanup.

The component is platform-specific because the supplied file is under the Linux AArch64 generated-code tree. The same scanner family is also present in the module tree for other platforms, but those variants are not part of the supplied component code and are therefore not described as implementation-identical here.

## Architecture Overview

The scanner sits between an Augeas configuration source and the parser generated around `parser.h`. Scanner state is supplied through the Flex `yyextra` field and is typed as `struct state *`.

```mermaid
flowchart LR
    Source["Augeas configuration source"] --> Init["augl_init_lexer"]
    Init --> Scanner["Reentrant Flex scanner"]
    Scanner --> Location["YYLTYPE location updates"]
    Scanner --> Tokens["Semantic values and parser tokens"]
    Tokens --> Parser["Augeas parser"]
    Scanner --> Errors["AUG_ESYNTAX error reporting"]
    Scanner --> Close["augl_close_lexer"]
```

### Component Boundaries

| Boundary | Implementation role |
|---|---|
| `struct state` | Supplies parser context through `YY_EXTRA_TYPE` and provides access to `state->info->filename`. |
| `augl_init_lexer` | Opens the source file, initializes the scanner, attaches the parser state, and selects the input stream. |
| `yylex` / `augl_lex` | Runs the generated state machine and returns tokens to the parser. The source aliases Flex names to the `augl_` prefix. |
| `YYLTYPE` | Carries filename, line, column, and error context through the parser interface. |
| `augl_get_info` | Retrieves `struct info` from scanner extra data for filename and error reporting. |
| `augl_close_lexer` | Closes the scanner's input stream at end of input or on an unterminated comment. |

## Scanner State and Location Model

`YYLTYPE` is declared as an alias of `struct info` for the parser interface. Each matched token invokes `YY_USER_ACTION`, which performs three updates:

- Advances the ending column by the matched token length.
- Sets the token filename from `augl_get_info(yyscanner)->filename`.
- Sets the token error destination from `augl_get_info(yyscanner)->error`.

The scanner uses two location macros:

- `LOCATION_STEP` moves the first position to the previous last position.
- `LOCATION_LINES` resets the last column and advances the last line count.

The helper `loc_update` scans matched text for newline characters. This is used for quoted strings and regular expressions whose contents may span lines. Flex also updates the active buffer's line and column fields for rules that can match end-of-line.

```mermaid
flowchart TD
    Match["Flex rule matches text"] --> Action["YY_USER_ACTION"]
    Action --> Filename["Attach filename and error context"]
    Action --> Columns["Advance last column"]
    Match --> Newline["Matched text contains newline"]
    Newline --> Lines["Update line and column"]
    Columns --> Location["YYLTYPE token location"]
    Lines --> Location
```

## Lexical Rules

The generated scanner contains 29 rules, including the EOF and error paths. The important token classes are:

| Input class | Result or behavior |
|---|---|
| Whitespace and line-oriented separators | Updates location state and produces no parser token. |
| Double-quoted strings | Unescapes the contents with `STR_ESCAPES`, stores the result in `yylval->string`, and returns `DQUOTED`. |
| Case-insensitive regular expressions | Converts the literal with `regexp_literal`, sets `nocase` to `1`, and returns `REGEXP`. |
| Case-sensitive regular expressions | Converts the literal with `regexp_literal`, sets `nocase` to `0`, and returns `REGEXP`. |
| Single-character syntax | Returns the matched character directly. |
| `module`, `let rec`, `let`, `string`, `regexp`, `lens`, `in`, and `autoload` | Return the corresponding `KW_*` token. |
| `test`, `get`, `put`, and `after` | Return the corresponding test-related keyword token. |
| `->`-style arrow syntax | Returns `ARROW`. |
| Quoted identifiers | Copies the lexeme with `strndup` and returns `QIDENT`. |
| Lowercase identifiers | Copies the lexeme with `strndup` and returns `LIDENT`. |
| Uppercase identifiers | Copies the lexeme with `strndup` and returns `UIDENT`. |
| Unexpected characters | Reports `AUG_ESYNTAX` with filename, line, column, and character details. |

The scanner relies on helper behavior supplied by the Augeas lexer and parser sources, including `unescape`, `regexp_c_locale`, `RX_ESCAPES`, `STR_ESCAPES`, token definitions, and the `struct state`, `struct info`, and `struct string` declarations. Those declarations are included through `syntax.h`, `errcode.h`, and `parser.h` in the generated source.

## Comment Handling

The scanner has two start conditions: `INITIAL` and `COMMENT`. When the opening block-comment pattern is matched, it stores `1` in `comment_depth` and enters `COMMENT` mode. Nested opening delimiters increment the depth, and closing delimiters decrement it. The scanner returns to `INITIAL` only when the depth reaches zero.

An EOF in `INITIAL` closes the input stream and terminates scanning normally. An EOF in `COMMENT` reports a missing `*)`, closes the input stream, and terminates scanning. This makes nested comments a lexical concern rather than a parser concern.

```mermaid
stateDiagram-v2
    [*] --> Initial
    Initial --> Comment: opening comment
    Comment --> Comment: nested opening comment
    Comment --> Comment: closing comment while depth remains
    Comment --> Initial: closing comment at depth zero
    Initial --> [*]: EOF and close input
    Comment --> [*]: EOF, report missing comment terminator
```

## Initialization and Shutdown

The public Augeas-specific lifecycle is:

1. `augl_init_lexer` reads the filename from `state->info->filename`.
2. It opens the file in read mode.
3. It calls `augl_lex_init`, which allocates and initializes the reentrant Flex scanner.
4. It stores `state` as scanner extra data with `augl_set_extra`.
5. It assigns the opened file with `augl_set_in`.
6. Parsing repeatedly calls the scanner entry point for tokens.
7. At normal EOF, or after an unterminated comment, `augl_close_lexer` closes the file and clears the scanner input stream.

If opening the file or initializing the scanner fails, `augl_init_lexer` closes any already-open file and returns `-1`. Successful initialization returns `0`.

```mermaid
sequenceDiagram
    participant Caller
    participant Init as "augl_init_lexer"
    participant Flex as "Flex scanner"
    participant Parser
    participant Close as "augl_close_lexer"

    Caller->>Init: provide struct state
    Init->>Init: read filename and fopen
    Init->>Flex: augl_lex_init
    Init->>Flex: attach state and input FILE
    Flex-->>Init: scanner ready
    Init-->>Caller: return 0
    Parser->>Flex: request next token
    Flex-->>Parser: token and semantic value
    Parser->>Flex: request tokens until EOF
    Flex->>Close: close input at EOF
    Close-->>Flex: input cleared
```

## Reentrant Input Management

The generated Flex runtime keeps scanner state in `struct yyguts_t`. This includes the input and output streams, current text and length, line and column values, semantic and location pointers, start-condition state, and a stack of `YY_BUFFER_STATE` objects.

The runtime supports three input modes:

- `yy_scan_buffer` scans a caller-owned buffer that already ends with two end-of-buffer characters.
- `yy_scan_string` copies and scans a NUL-terminated string.
- `yy_scan_bytes` copies an explicit byte range and appends the required end-of-buffer characters.

File input uses a default buffer size of 16 KiB, with reads limited by an 8 KiB read size in the normal configuration. The buffer grows when a token or retained input exceeds the available capacity. Allocation uses `malloc`, `realloc`, and `free` through the scanner-specific `yyalloc`, `yyrealloc`, and `yyfree` functions.

The buffer stack supports `yypush_buffer_state` and `yypop_buffer_state`, while `yy_switch_to_buffer` changes the active buffer without changing the lexical start condition. `yyrestart` reinitializes the current buffer for a different file.

## Token Processing Flow

```mermaid
flowchart TD
    Input["Input bytes"] --> Buffer["Active YY_BUFFER_STATE"]
    Buffer --> Match["Flex DFA tables"]
    Match --> Rule["Select lexical rule"]
    Rule --> Skip["Skip whitespace or comment text"]
    Rule --> Value["Populate yylval and YYLTYPE"]
    Rule --> Error["Report syntax error"]
    Value --> Token["Return parser token"]
    Skip --> Match
    Error --> Continue["Continue or terminate scan"]
    Token --> Parser["Parser consumes token"]
```

The DFA is represented by generated tables such as `yy_accept`, `yy_ec`, `yy_meta`, `yy_base`, `yy_def`, `yy_nxt`, and `yy_chk`. These tables are implementation details of the generated scanner and should normally be regenerated from the lexer source rather than edited directly.

## Error and Resource Behavior

The scanner reports lexical errors through the error object stored in `struct info`. Unexpected characters include the source filename, current line, first column, and character. An unterminated nested comment reports the same error category and identifies the missing closing delimiter.

Several lower-level failures are fatal Flex runtime errors. For example, allocation failure, input-buffer overflow, a scanner jam, or an invalid internal state calls `yy_fatal_error`, writes the message to standard error, and exits with `YY_EXIT_FAILURE` (value `2`). These failures do not return an ordinary parser error.

Resource ownership is split deliberately:

- `augl_init_lexer` owns the `FILE` opened for the parser source.
- `augl_close_lexer` closes that stream and sets the scanner input to `NULL`.
- Flex-owned buffers are released by `yy_delete_buffer` and `yylex_destroy`.
- Buffers supplied to `yy_scan_buffer` are marked as caller-owned, while buffers created by `yy_scan_string` and `yy_scan_bytes` are copied and released by the scanner.

## Build and Source Provenance

The supplied implementation is generated C code. Its embedded line directives identify the source lexer as `lexer.l`; the generated file also includes `config.h`, `syntax.h`, `errcode.h`, and `parser.h`. Changes to lexical behavior should be made in the lexer source and regenerated, not made directly to the large DFA tables.

Source file in this repository: [Augeas generated lexer](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/generated/linux/aarch64/code/lexer.c).

The module tree also lists platform-specific Augeas and Augeas GNU portability artifacts, including Linux and macOS variants. Because only the Linux AArch64 lexer component was supplied, this document treats those entries as build variants and does not infer behavioral differences between them.

## Operational Considerations

- **Use the reentrant API consistently.** The scanner stores all mutable state in `yyscan_t`; callers must pass the correct scanner instance to accessors and tokenization functions.
- **Preserve location initialization.** `YY_USER_INIT` calls `LOCATION_STEP`, so parser-provided location storage must be valid before the first token is requested.
- **Keep parser and lexer definitions synchronized.** Returned `KW_*`, `DQUOTED`, `REGEXP`, `QIDENT`, `LIDENT`, `UIDENT`, and `ARROW` values must match the declarations in `parser.h`.
- **Do not bypass cleanup.** Normal EOF and error EOF paths close the source file, while scanner destruction is responsible for Flex buffers and scanner memory.
- **Treat generated code as an output.** Regeneration is the safe maintenance path for lexical rule changes.

## Limitations of the Supplied Component

The supplied Database Core component exposes the lexical front end only. It does not show database connection management, schema creation, SQL execution, query scheduling, persistent storage, or osquery table registration. Those responsibilities may exist elsewhere in the broader repository, but they cannot be attributed to this module from the provided component code.
