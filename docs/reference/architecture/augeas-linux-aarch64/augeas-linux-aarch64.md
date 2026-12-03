# Augeas Linux Aarch64

The Augeas Linux Aarch64 module is the generated, architecture-specific parser runtime used to read Augeas lens and configuration-language source files on Linux Aarch64. It combines a reentrant Flex scanner with a pure Bison parser and produces an abstract syntax tree of Augeas terms, values, types, declarations, tests, and tree literals.

This module is generated C code under `libraries/cmake/source/augeas/generated/linux/aarch64/code`. The implementation is platform-specific because it is compiled into the Linux Aarch64 Augeas artifact, but its language behavior is shared with the corresponding generated platform variants.

## Module Scope

The module contains three cooperating generated interfaces and two implementation units:

| File | Responsibility |
| --- | --- |
| [`lexer.c`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/generated/linux/aarch64/code/lexer.c) | Flex scanner, input-buffer management, tokenization, comments, and source locations. |
| [`parser.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/generated/linux/aarch64/code/parser.h) | Bison token definitions, semantic-value union, location type, and parser-facing state declarations. |
| [`parser.c`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/generated/linux/aarch64/code/parser.c) | Bison grammar engine, AST construction actions, file-level parse orchestration, and syntax diagnostics. |

The core component inventory maps the scanner structures to `lexer.c`, parser semantic types to `parser.h`, and parser-facing values to `parser.c`.

## Architecture Overview

```mermaid
flowchart LR
    Source["Augeas source file"] --> Init["augl_parse_file"]
    Init --> LexerInit["augl_init_lexer"]
    LexerInit --> Scanner["Reentrant Flex scanner"]
    Scanner --> Tokens["Tokens and source locations"]
    Tokens --> Parser["Bison parser augl_parse"]
    Parser --> Actions["Semantic actions"]
    Actions --> Terms["Augeas term tree"]
    Parser --> Errors["Syntax and memory errors"]
    Errors --> Diagnostic["Augeas error context"]
```

`augl_parse_file` creates the filename and error context, initializes a scanner, invokes `augl_parse`, and returns a constructed `struct term` tree. The scanner supplies semantic values and locations through the Bison interface. Parser actions then construct terms and values using Augeas internal constructors.

## Processing Flow

```mermaid
sequenceDiagram
    participant Caller
    participant ParserFile as "augl_parse_file"
    participant Scanner as "Flex scanner"
    participant Parser as "Bison parser"
    participant AST as "Term constructors"

    Caller->>ParserFile: Parse a lens file
    ParserFile->>Scanner: Open file and initialize scanner state
    ParserFile->>Parser: Invoke augl_parse
    Parser->>Scanner: Request next token
    Scanner-->>Parser: Token, semantic value, and location
    Parser->>AST: Reduce grammar production
    AST-->>Parser: Construct term or value
    Parser-->>ParserFile: Return parse status and term tree
    ParserFile->>Scanner: Close input and destroy scanner
    ParserFile-->>Caller: Return success or diagnostic
```

## Lexical Scanning

The scanner is reentrant and stores all mutable state in `struct yyguts_t`. Its user-defined extra value is `struct state`, which carries the current `struct info` pointer and nested comment depth. This allows multiple scanner instances to coexist without relying on global scanner input state.

### Scanner State and Locations

The scanner exposes the following important generated structures:

- `yy_buffer_state` stores the input stream, character buffer, buffer position, line and column counters, end-of-buffer status, and ownership flags.
- `yyguts_t` stores the reentrant scanner state, buffer stack, current token pointers, semantic-value pointer, location pointer, start-condition state, and debug flag.
- `yy_trans_info` is the generated transition record used by the Flex tables.
- `YYLTYPE` is the parser location type shared with the scanner. The scanner updates filename, error context, line, and column information for every token.
- `info`, `state`, and `string` are Augeas-side context types used to associate source positions and filenames with parser output.

The scanner uses `YY_USER_ACTION` to update the token location and copy the current filename and error context from `augl_get_info`. Newline-aware rules update line and column positions, while `loc_update` handles embedded newlines in quoted strings and regular expressions.

### Token Categories

The generated scanner recognizes:

- Quoted strings and regular expressions, including case-sensitive and case-insensitive forms.
- Lowercase, uppercase, and quoted identifiers, returned as `LIDENT`, `UIDENT`, and `QIDENT`.
- Operators such as composition, union, subtraction, concatenation, application, and arrows.
- Language keywords including `module`, `autoload`, `let`, `let rec`, `in`, `string`, `regexp`, `lens`, `test`, `get`, `put`, and `after`.
- Nested comments using the `COMMENT` start condition.
- Unexpected characters and unterminated comments, which are reported through the Augeas error mechanism.

Quoted strings are unescaped with `STR_ESCAPES`. Regular-expression literals are unescaped with `RX_ESCAPES` and normalized through `regexp_c_locale` before being placed in the semantic value.

### Scanner Buffer Lifecycle

The Flex runtime supports file-backed, string-backed, and byte-backed input. `yy_create_buffer` allocates a buffer with two end-of-buffer sentinels, while `yy_scan_string` and `yy_scan_bytes` create buffers for in-memory content. Buffer switching and stacking are supported through `yy_switch_to_buffer`, `yypush_buffer_state`, and `yypop_buffer_state`.

The scanner initializes with `augl_init_lexer`, which opens the filename stored in the parser state, creates a reentrant scanner, associates the `struct state` through `yyextra`, and assigns the opened file as scanner input. `augl_close_lexer` closes that file, and `yylex_destroy` releases scanner buffers and internal allocations.

## Parser Interface

`parser.h` defines the contract between the scanner and the Bison parser. The token enumeration assigns stable generated values to lexical categories from `DQUOTED` through `KW_AFTER`. The `YYSTYPE` union carries parser semantic values:

- `struct term *` for expressions and declarations.
- `struct type *` for type expressions.
- `struct ident *` and `struct tree *` for identifier and tree productions.
- `char *` for names and string values.
- A regular-expression pair containing a pattern and `nocase` flag.
- Integer test-result values and repetition quantifiers.

`YYLTYPE` carries first and last line and column positions. In the generated implementation, the effective location object is the Augeas `struct info` type, allowing locations to carry the filename and error sink in addition to coordinates.

The `struct state` declaration in the parser interface is the scanner-specific context shared by both generated units. Its `comment_depth` field enables nested comment tracking without adding parser-global state.

## Grammar and AST Construction

The Bison parser contains 61 grammar rules and 113 parser states. Its semantic actions construct the internal Augeas representation rather than merely validating syntax.

### Declarations and Bindings

The parser builds module declarations with `make_module`, ordinary bindings with `make_bind`, recursive bindings with `make_bind_rec`, and local bindings with `make_let`. Parameter lists are converted into function terms using `build_func`.

Recursive lens definitions are desugared. `make_bind_rec` creates a fresh recursive-lens placeholder, applies the recursive-checking primitive, and binds the resulting expression. This preserves the language semantics while allowing recursive lenses to participate in larger expressions.

### Expressions and Values

Expression reductions cover:

- Composition through `A_COMPOSE`.
- Union through `A_UNION`.
- Subtraction through `A_MINUS`.
- Concatenation through `A_CONCAT`.
- Function or lens application through `A_APP`.
- Bracket expressions through `A_BRACKET`.
- Repetition with `*`, `+`, and optional quantifiers.
- Identifiers, unit values, strings, regular expressions, and tree literals.

`make_string_term` creates string values, while `make_regexp_term` records the normalized pattern and case-sensitivity setting. Tree productions are combined with `tree_concat` and wrapped as `V_TREE` values by `make_tree_value`.

### Tests

The grammar recognizes `get` and `put` test forms. `make_get_test` builds the application of `get` to a lens and argument. `make_put_test` composes the corresponding `get`, command expression, and `put` applications. `make_test` records the test expression, optional result, result tag, declarations, and source location.

## Error Handling

The module reports errors with source-aware Augeas diagnostics rather than exposing raw Bison details directly.

- The scanner reports unexpected characters with filename, line, column, and character information.
- An EOF in `COMMENT` mode reports a missing closing `*)`.
- The parser enables verbose Bison syntax errors and passes them to `augl_error`.
- File-open failures are reported as `file not found`.
- Parser return code `1` is converted to a syntax error, while return code `2` is converted to a parser memory-exhaustion error.
- Location data is cloned into constructed terms so diagnostics remain associated with the originating source span.

`augl_error` selects the best available location from the parser location, scanner state, or partially built term. It then calls `syntax_error` with the selected filename, coordinates, and shared error context.

## Memory and Resource Management

The generated scanner allocates buffers through `malloc`, `realloc`, and `free` wrappers. It owns buffers created from files, strings, and bytes, and releases them during buffer deletion or scanner destruction. The parser uses an initial stack depth of 200 and can grow its state, semantic-value, and location stacks up to a maximum depth of 10,000.

The parse entry point manages the filename reference, scanner lifetime, and parser result. Successful parsing returns a term tree through the caller-provided pointer. Error paths release the filename reference and leave term cleanup to the surrounding Augeas ownership model, as indicated by the generated source's term cleanup comment.

## Linux Aarch64 Considerations

This module is the Linux Aarch64 generated variant. The generated source uses standard C integer types and Flex's fixed-width scanner types, so token and parser behavior is intended to remain architecture-independent. Platform-specific concerns are concentrated in compilation, ABI alignment, allocator behavior, and the generated build output rather than in grammar semantics.

The scanner includes `config.h` before standard headers so build-time feature definitions are visible before Flex includes `stdio.h`. The implementation also provides conditional integer definitions for C99 and older environments and uses compiler attributes when available.

## Debugging and Maintenance

Set the `YYDEBUG` environment variable before parsing to enable the parser debug flag. When enabled, Bison emits token reads, state transitions, reductions, and syntax diagnostics. The generated parser also exposes `yydebug` under its renamed Augeas symbol namespace.

Because these files are generated from Flex and Bison inputs, changes should normally be made in the source grammar or scanner definitions and then regenerated for Linux Aarch64. Direct edits to generated tables, token numbers, or semantic actions are fragile and can diverge from the other platform variants.

## Related Platform Variants

The module tree contains corresponding Augeas parser artifacts for Linux x86_64, macOS Aarch64, and macOS x86_64. They implement the same scanner and grammar roles with platform-specific generated paths. The Linux Aarch64 variant should therefore be evaluated for behavioral parity when parser or lexer sources are regenerated.
