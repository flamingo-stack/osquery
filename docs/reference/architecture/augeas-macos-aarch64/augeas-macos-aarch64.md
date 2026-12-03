# Augeas Macos Aarch64

## Overview

The Augeas Macos Aarch64 module is the macOS ARM64 build of Augeas's generated language front end. It converts Augeas lens source files into an abstract syntax tree that the rest of Augeas can type-check, evaluate, and use for configuration transformation.

This module is generated C code rather than hand-written application logic. Its two primary stages are:

1. A reentrant Flex scanner reads a lens file, tracks source locations, skips nested comments, and emits tokens.
2. A Bison parser consumes those tokens and constructs typed Augeas terms, values, declarations, tests, and tree constants.

The implementation is compiled for macOS on the AArch64 architecture. The generated scanner and parser retain the same language contract as the other platform and architecture variants in the module tree; the platform-specific copy exists so the build can select generated artifacts for the target toolchain.

## Scope And Source Layout

The module contains three generated files:

| File | Responsibility |
| --- | --- |
| `libraries/cmake/source/augeas/generated/macos/aarch64/code/lexer.c` | Reentrant Flex scanner, input buffering, token recognition, source locations, and lexer lifecycle. |
| `libraries/cmake/source/augeas/generated/macos/aarch64/code/parser.c` | Bison LALR parser, grammar reductions, AST construction, error reporting, and file-level parse entry point. |
| `libraries/cmake/source/augeas/generated/macos/aarch64/code/parser.h` | Shared token declarations, semantic value union, location type, parser entry point, and scanner state declaration. |

The generated files are part of the vendored Augeas implementation assembled by osquery's CMake dependency configuration. Changes should normally be made to the lexer or parser source templates and then regenerated, rather than editing the generated tables directly.

## Architecture Overview

```mermaid
flowchart LR
    Input["Augeas Lens File"] --> Init["augl_parse_file"]
    Init --> LexerInit["augl_init_lexer"]
    LexerInit --> Scanner["Reentrant Flex Scanner"]
    Scanner --> Tokens["Tokens and Semantic Values"]
    Tokens --> Parser["Bison Parser"]
    Parser --> Terms["Augeas Term Tree"]
    Terms --> Consumer["Augeas Type Checking and Evaluation"]
    Scanner --> Locations["Filename, Line, and Column Metadata"]
    Locations --> Parser
    Parser --> Errors["Syntax Diagnostics"]
    Scanner --> Errors
```

At the boundary between scanner and parser, the scanner returns token kinds such as `DQUOTED`, `REGEXP`, `LIDENT`, `UIDENT`, `QIDENT`, `ARROW`, and the `KW_*` keyword tokens. Semantic values carry strings, regular-expression data, terms, types, trees, integer test results, and repetition quantifiers through the `YYSTYPE` union.

## Runtime Flow

### Lexer Initialization

`augl_parse_file` in `parser.c` creates an `info` record for the requested filename and error sink, initializes a small scanner `state`, and calls `augl_init_lexer`. The lexer opens the file for reading, creates a reentrant scanner with `augl_lex_init`, associates the parser state through Flex's extra-data facility, and installs the file as the scanner input stream.

The scanner is intentionally reentrant. Its opaque `yyscan_t` handle points to a `yyguts_t` instance containing input and output streams, the active buffer stack, start condition, current token text, semantic value pointer, location pointer, and user-defined `state` data.

### Token Recognition

The scanner uses generated transition tables and 29 rules. The language-level actions include:

- Updating line and column positions for ordinary text and multiline constructs.
- Returning punctuation directly for grammar operators.
- Returning keywords for module declarations, bindings, types, tests, and lens operations.
- Unescaping double-quoted strings and returning `DQUOTED`.
- Normalizing regular-expression literals through `regexp_literal` and returning `REGEXP`.
- Copying qualified, lower-case, and upper-case identifiers into `QIDENT`, `LIDENT`, and `UIDENT` semantic values.
- Entering a `COMMENT` start condition for `(*` comments.
- Maintaining `comment_depth` so nested comments are supported.
- Reporting an `AUG_ESYNTAX` error for unexpected characters or an unterminated comment.

The scanner uses a buffer state with a default capacity of 16,384 bytes and reads ordinary input through `fread`. String and byte-buffer helper APIs are also generated, allowing callers to scan memory-backed input when required by the surrounding Augeas code.

### Parsing And AST Construction

The parser is a pure, pull-mode Bison parser with 36 terminal symbols, 25 nonterminals, 61 grammar rules, and 113 parser states. `augl_parse` repeatedly requests tokens from `augl_lex`, shifts them onto its state, semantic-value, and location stacks, and reduces grammar productions into Augeas terms.

The grammar recognizes:

- Module declarations with optional `autoload` directives.
- `let` and `let rec` declarations.
- Function parameters and arrow types.
- Composition, union, subtraction, concatenation, and application expressions.
- Identifiers, strings, regular expressions, unit values, and bracketed expressions.
- Repetition operators using `*`, `+`, and `?`.
- `get` and `put` tests, including `after` commands and special `?` and `*` outcomes.
- Tree constants composed of labeled branches and optional string values.

Semantic actions construct the internal representation immediately. For example, expression operators become binary or unary terms, string and regular-expression literals become value terms, and declarations become binding or test terms linked into declaration lists.

```mermaid
flowchart TD
    Start["Start"] --> Module["module IDENT = ..."]
    Module --> Decls["Declarations"]
    Decls --> Binding["let or let rec"]
    Decls --> Test["test get or put"]
    Decls --> Empty["No More Declarations"]
    Binding --> Expression["Expression"]
    Test --> Expression
    Expression --> Compose["Composition, Union, Minus, or Concatenation"]
    Expression --> Apply["Application and Repetition"]
    Expression --> Literal["Identifier, String, Regexp, or Tree"]
    Compose --> Term["Augeas Term"]
    Apply --> Term
    Literal --> Term
    Term --> Empty
```

## Core Components

### Lexer Components

- `YYLTYPE` is the location type used by scanner actions and parser reductions. In this generated variant it aliases Augeas's `struct info`, allowing locations to retain filename and error-context references in addition to line and column values.
- `info` carries the current source filename and error destination. Scanner actions obtain it through `augl_get_info`.
- `state` is the scanner's user-defined context. It contains the `info` pointer and the current nested-comment depth.
- `string` represents reference-counted Augeas strings used for filenames and semantic values.
- `yy_buffer_state` owns the active input buffer, file stream, cursor, capacity, end-of-buffer state, and line and column counters.
- `yy_trans_info` is the generated transition-table record containing verification and next-state values.
- `yyguts_t` is the complete reentrant scanner state, including the user context, buffer stack, current token, semantic value, location value, and scanner control flags.

The generated public scanner operations include `augl_lex`, `augl_lex_init`, `augl_lex_init_extra`, `augl_lex_destroy`, `augl_scan_string`, `augl_scan_bytes`, buffer switching and stack operations, stream accessors, location accessors, and semantic-value accessors. The `augl_` prefix is applied through macros so multiple generated scanners can coexist without exporting generic `yy*` names.

### Parser Components

- `augeas` is the parser's Augeas context type used by `augl_parse_file` for error handling and allocation reporting.
- `string` is the semantic string representation used for identifiers, filenames, and literal values.
- `value` represents literal or constructed values attached to terms, including strings, regular expressions, units, and tree origins.
- `yypcontext_t` packages the parser state, unexpected token, and location used to calculate detailed syntax-error messages.
- `YYLTYPE` is the location record passed through parser reductions. The generated parser uses Augeas's `struct info` so every constructed term can retain source provenance.
- `ident` represents identifier-related syntax in the Augeas language.
- `info` records source range, filename, and error sink metadata.
- `state` connects parser setup to scanner state and tracks nested comments.
- `term` is the central abstract syntax tree node for modules, bindings, applications, operators, values, tests, and repetitions.
- `tree` represents the branch structure used by tree constants.
- `type` represents lens-language types, including `string`, `regexp`, `lens`, and arrow types.

## Important Parser Transformations

### Function Bindings

A declaration with parameters is converted into a function term by `build_func`. The parser therefore presents a uniform term representation to later phases whether a binding was written with parameters or as a parameterless expression.

### Recursive Lens Bindings

`let rec` is desugared into a controlled recursive-lens construction. The parser creates a fresh lens placeholder, builds a typed lambda around the recursive expression, and applies the internal recursive-checking operation represented by `LNS_CHECK_REC_NAME`. This preserves recursive lens semantics while giving later type-checking stages an explicit structure to validate.

### Local Let Expressions

A local `let` expression is transformed into an application of a lambda containing the body to a lambda containing the bound expression. This makes lexical binding explicit in the term tree and avoids requiring a separate evaluation rule for local declarations.

### Tests

`get` tests become an application of the identifier `get` to a lens and argument. `put` tests are assembled as `put lens (commands (get lens argument)) argument`, preserving the language's get-transform-put testing semantics. Special test results map `?` to print behavior and `*` to exception behavior.

### Source Locations

The scanner updates line and column state as it consumes input. Parser locations are merged from the first symbol to the last symbol in a production, and `clone_info` attaches an independent source record to constructed terms. Consequently, syntax and semantic diagnostics can identify the original filename and source range instead of only reporting a parser state.

## Error Handling And Resource Ownership

The scanner reports unexpected characters, scanner jams, input failures, and missing comment terminators. At end of input it closes the file through `augl_close_lexer`, which retrieves the current input stream, closes it, and clears the scanner's input handle.

The parser reports errors through `augl_error`. It distinguishes three outcomes from the parse routine:

- `0`: successful parse and a populated term tree, when the input contains a valid module.
- `1`: syntax failure; the parser reports a syntax error and the caller enters the failure path.
- `2`: memory exhaustion; the parser reports that parsing ran out of memory and forwards the condition to Augeas's allocation error handling.

The parser cleans up lookahead values and stack storage before returning. `augl_parse_file` closes and destroys the scanner after parsing, releases the filename reference, and leaves the caller with either the constructed term tree or an error result. The source includes a known limitation: the generated semantic construction path contains a FIXME noting that not every allocation failure is checked.

## Debugging And Diagnostics

Parser tracing can be enabled by setting the `YYDEBUG` environment variable before calling `augl_parse_file`. The parser then emits state transitions, shifted tokens, reductions, and stack information through Bison's debug output. The generated parser also computes expected-token lists for syntax errors, producing messages such as an unexpected token followed by the tokens expected in the current grammar state.

When investigating a failure on macOS Aarch64, inspect the following layers in order:

1. File opening in `augl_init_lexer`.
2. Scanner location and token actions in `augl_lex`.
3. The token stream and semantic values passed to `augl_parse`.
4. Grammar reductions and AST constructors in `parser.c`.
5. Error propagation through `augl_error` and the enclosing Augeas context.

## Build And Portability Notes

The generated scanner includes `config.h` before standard headers so configuration feature definitions are available before Flex includes `stdio.h`. It uses C99 integer types when available and provides fallback Flex integer definitions for older environments. The parser similarly selects portable integer and size types and includes compatibility paths for systems with differing standard-library guard macros.

The macOS Aarch64 identity is expressed by the generated source directory and build target, not by a separate runtime dispatch mechanism. The scanner's algorithm and parser tables are architecture-neutral data structures; the build system compiles this copy with the macOS Aarch64 configuration and ABI.

## Relationship To Sibling Variants

The module tree contains corresponding Augeas generated front ends for Linux Aarch64, Linux x86_64, and macOS x86_64. Those variants provide the same conceptual lexer and parser stages for their target builds. The Augeas Macos Aarch64 module should therefore be treated as a platform-specific generated artifact, not as an independent language dialect.

The module also has generated Augeas gnulib variants for platform support. Those components provide portability shims for locale, standard I/O, allocation, time, file metadata, and related C-library types. They are build dependencies of the broader Augeas integration, while the lexer and parser documented here own language recognition and AST construction.

## Maintenance Guidance

When changing the Augeas language:

1. Update the authoritative lexer or parser template used by the dependency build.
2. Regenerate the macOS Aarch64 scanner and parser together so token numbers, semantic types, and grammar tables remain synchronized.
3. Compare generated output with the sibling platform variants for unintended divergence.
4. Exercise valid modules, nested comments, strings, regular expressions, recursive lenses, tree constants, and malformed input.
5. Confirm that scanner buffers and parser stacks are released on success, syntax failure, and memory exhaustion.

Avoid hand-editing generated transition tables, parser tables, token numbers, or Bison skeleton code. Such edits are difficult to reproduce and can cause the macOS Aarch64 artifact to diverge silently from the source grammar.

## Ecosystem Context

The repository graph records osquery as consuming no pinned upstream artifact for this documentation snapshot and publishing no artifact consumed by another indexed repository. Coverage is partial, so the absence of recorded consumers is not proof that no external repository uses the repository. The Augeas Macos Aarch64 module is best understood as an internal generated build component within osquery rather than a separately versioned package.

## Source Files

- [Lexer source](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/generated/macos/aarch64/code/lexer.c)
- [Parser source](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/generated/macos/aarch64/code/parser.c)
- [Parser interface](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/generated/macos/aarch64/code/parser.h)
