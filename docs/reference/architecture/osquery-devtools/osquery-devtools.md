# Osquery Devtools

## Overview

The Osquery Devtools module implements the interactive and scripted osquery shell. It provides a SQLite-compatible command-line experience over osquery's virtual database, allowing developers and operators to inspect tables, execute SQL, inspect schemas, run scheduled query packs, and connect to an extension socket for remote debugging.

The implementation is concentrated in [`osquery/devtools/shell.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/devtools/shell.cpp). Although the shell is modeled after the SQLite command-line utility, it delegates query execution and table discovery to osquery services. The shell can therefore work against the managed local database or an extension through the same input and output pipeline.

The module's indexed core data structures are `callback_data`, `prettyprint_data`, and the platform-specific `rusage` structure. These structures carry query output state, accumulated pretty-print results, and timer measurements through the shell lifecycle.

## Responsibilities

Osquery Devtools has five closely related responsibilities:

- **Interactive input:** Reads commands with prompts, continuation lines, history, Ctrl-C handling, and table-name completion.
- **SQL execution:** Executes one or more SQL statements against the managed SQLite database, or forwards them to an extension socket.
- **Result formatting:** Renders rows as pretty output, JSON, line-oriented output, columns, lists, or CSV.
- **Shell administration:** Implements dot commands such as `.tables`, `.schema`, `.show`, `.mode`, `.connect`, and `.timer`.
- **Diagnostic execution:** Runs a configured query pack and reports execution timing, errors, active settings, extensions, and database information.

## Architecture Overview

The shell is an adapter between user input and osquery's existing runtime services. It does not implement tables itself. Instead, it obtains table names and schemas from the registry, executes local SQL through the database manager, and uses the extension client when a remote socket is selected.

```mermaid
flowchart TD
    Input["Interactive terminal, script, or CLI argument"] --> Launcher["launchIntoShell"]
    Launcher --> Parser["process_input and do_meta_command"]
    Parser --> Local["Local SQL execution"]
    Parser --> Remote["Remote extension execution"]
    Local --> Database["SQLiteDBManager"]
    Remote --> Extension["ExtensionManagerClient"]
    Database --> Callback["shell_callback"]
    Extension --> Callback
    Callback --> Formatter["Output formatter"]
    Formatter --> Output["stdout or diagnostic output"]
    Parser --> Registry["RegistryFactory table metadata"]
    Parser --> Config["Config packs"]
```

### Runtime Boundaries

| Boundary | Role in Osquery Devtools |
| --- | --- |
| SQLite | Parses and executes local statements, exposes statement metadata, and supplies SQLite error codes. |
| `SQLiteDBManager` | Provides the managed local database and coordinates database access and affected-table cleanup. |
| Table registry | Supplies table names for `.tables` and completion, and table column definitions for `.schema`. |
| Extension manager | Executes SQL remotely and returns rows and query-column metadata when `.connect` is active. |
| Configuration subsystem | Supplies named packs and their scheduled queries to `runPack`. |
| Linenoise | Provides interactive prompts, command history, and table completion. |
| osquery formatting utilities | Render `QueryData` as aligned text or JSON in pretty mode. |

The repository ecosystem snapshot records no upstream artifacts or downstream consumers for this repository. Its coverage is partial, so the absence of a recorded consumer does not prove that no external component uses the module.

## Core Data Structures

### `callback_data`

`callback_data` is the mutable execution context shared by the shell, SQL callback, and output routines. It contains:

- Output streams for query results, SQLite tracing, and logging.
- The active output mode and header setting.
- Row counters and column width arrays.
- The field separator, null-value text, and output filename.
- The currently prepared SQLite statement.
- Explain-mode indentation state.
- A pointer to `prettyprint_data` for buffered pretty or JSON output.

The structure is initialized by `main_init` and then adjusted by command-line flags and dot commands. Every query callback receives it so that formatting decisions remain consistent for the complete statement.

### `prettyprint_data`

`prettyprint_data` buffers the result needed by pretty output. It stores:

- The accumulated `osquery::QueryData` rows.
- The first-seen column order.
- Maximum display lengths for each column.

The callback collects rows into this structure instead of printing each row immediately. After the statement completes, `pretty_print_if_needed` selects one of three renderers: JSON pretty output, compact JSON output, or aligned osquery pretty output. The buffers are cleared after rendering so a later statement starts with fresh state.

### `rusage`

On POSIX platforms, `rusage` comes from the system resource API. On Windows, the shell defines a compatible structure containing user and system `FILETIME` values. `beginTimer` captures CPU and wall-clock start values, while `endTimer` prints real, user, and system time when the timer is enabled.

## Input And Command Processing

The shell supports three input sources:

1. An interactive terminal, recognized through `platformIsatty`.
2. Standard input connected to a file or pipe.
3. A single command or SQL statement supplied as a command-line argument.

`launchIntoShell` selects the source after initializing SQLite, registering the shell SQL helper, installing the interrupt handler, and applying shell flags. Interactive sessions load and save history under the osquery home directory and enable table completion.

### Input State Machine

```mermaid
stateDiagram-v2
    [*] --> Initialized
    Initialized --> InteractiveInput: "terminal detected"
    Initialized --> StreamInput: "pipe or file"
    Initialized --> DirectInput: "CLI argument present"
    InteractiveInput --> MetaCommand: "line starts with dot"
    StreamInput --> MetaCommand: "line starts with dot"
    InteractiveInput --> SqlBuffer: "SQL text"
    StreamInput --> SqlBuffer: "SQL text"
    SqlBuffer --> SqlBuffer: "statement incomplete"
    SqlBuffer --> Execute: "complete statement"
    MetaCommand --> InteractiveInput: "continue"
    MetaCommand --> StreamInput: "continue"
    Execute --> InteractiveInput: "interactive"
    Execute --> StreamInput: "script input"
    DirectInput --> Execute: "SQL argument"
    DirectInput --> MetaCommand: "dot-command argument"
    InteractiveInput --> [*]: "exit or end of input"
    StreamInput --> [*]: "end of input"
    DirectInput --> [*]: "command complete"
```

`process_input` accumulates lines until the buffer contains a semicolon and SQLite reports a complete statement. Blank lines and comments are ignored when they contain no executable content. A leading dot command is processed immediately when no SQL is pending. A `.types` line is treated specially: its SQL is passed to `meta_types` rather than executed as a normal query.

The parser supports quoted dot-command arguments and C-style backslash escapes. `resolve_backslashes` handles newlines, tabs, carriage returns, escaped backslashes, escaped quotes, and octal byte values. Boolean arguments accept numeric values or values understood by osquery's conversion utility. Integer arguments additionally support decimal, hexadecimal, and size suffixes such as `KiB`, `MiB`, `KB`, and `MB`.

## SQL Execution

### Local Execution

When no extension socket is selected, `shell_exec` obtains the managed database from `SQLiteDBManager`. It prepares statements one at a time, skips whitespace and comments, steps through result rows, invokes `shell_callback`, finalizes the statement, and continues with any remaining SQL text.

The database manager's attach lock protects preparation and the virtual-table SQL state. After all statements finish, the manager clears affected-table tracking. SQLite errors are copied before the database statement is finalized so callers can report stable error text.

### Remote Execution

When `FLAGS_connect` is non-empty, `shell_exec` delegates to `shell_exec_remote`. The remote path:

1. Creates an `ExtensionManagerClient` for the selected socket.
2. Sends the SQL query through the extension interface.
3. Requests query-column metadata separately to preserve column order.
4. Reconstructs arrays of column names and values for each returned row.
5. Sends those arrays through the same callback used by local execution.
6. Performs the selected final rendering.

This shared callback design keeps local and remote output behavior consistent. Remote failures are converted to SQLite-managed error strings so the caller can use the same reporting path as local failures.

```mermaid
sequenceDiagram
    participant User as "User or script"
    participant Shell as "Osquery Devtools"
    participant DB as "Local SQLite database"
    participant Ext as "Extension socket"
    participant Render as "Result renderer"
    User->>Shell: "Submit SQL"
    alt Local mode
        Shell->>DB: "Prepare and step statements"
        DB-->>Shell: "Rows and column metadata"
    else Connected mode
        Shell->>Ext: "query SQL"
        Ext-->>Shell: "Query rows"
        Shell->>Ext: "getQueryColumns SQL"
        Ext-->>Shell: "Column order"
    end
    Shell->>Render: "Invoke shell_callback"
    Render-->>User: "Formatted result or error"
```

## Result Formatting

The shell exposes six internal modes. The public command interface selects the supported modes listed below:

| Mode | Behavior |
| --- | --- |
| `pretty` | Buffers rows and prints aligned osquery output, compact JSON, or indented JSON according to the active flags. |
| `line` | Prints each column as a named value, with a blank line between records. |
| `column` | Prints aligned columns, optional headers, separator lines, and configured widths. |
| `list` | Prints one record per line using the configured separator. |
| `csv` | Quotes fields when required and uses a comma separator by default. |
| `semi` | Exists as an internal callback mode and appends a semicolon to each output record. |

`callback_data::showHeader` controls headers for column, list, and CSV output. Null values are replaced with the configured null-value string. CSV quoting accounts for control characters, separators, quotes, and non-printable data. The `set_table_name` helper, used by SQLite-compatible paths, also quotes destination table names when they contain characters that require escaping.

The formatting flow is:

```mermaid
flowchart LR
    Row["SQLite or extension row"] --> Callback["shell_callback"]
    Callback --> Mode{"Output mode?"}
    Mode --> Pretty["Buffer QueryData"]
    Mode --> Line["Print named values"]
    Mode --> Column["Calculate widths and align"]
    Mode --> List["Join fields with separator"]
    Mode --> Csv["Quote CSV fields"]
    Pretty --> Json["Pretty or compact JSON"]
    Pretty --> Text["Aligned osquery text"]
    Line --> Out["Output stream"]
    Column --> Out
    List --> Out
    Csv --> Out
    Json --> Out
    Text --> Out
```

## Dot Commands

The built-in help text defines the following commands:

| Command | Purpose |
| --- | --- |
| `.all TABLE` | Selects all columns from a table. |
| `.bail ON\|OFF` | Stops processing after an error when applicable to non-interactive input. |
| `.connect PATH` | Connects query execution to an osquery extension socket. |
| `.disconnect` | Returns query execution to the local database. |
| `.echo ON\|OFF` | Echoes input statements. |
| `.exit` or `.quit` | Leaves the shell. `.exit` may accept a numeric status. |
| `.features` | Lists enabled and disabled boolean feature flags. |
| `.headers ON\|OFF` | Toggles column headers. |
| `.help` | Prints shell help. |
| `.mode MODE` | Selects `csv`, `column`, `line`, `list`, or `pretty`. |
| `.nullvalue STR` | Sets the replacement text for SQL NULL values. |
| `.print TEXT...` | Prints literal text. |
| `.schema [TABLE]` | Prints generated `CREATE TABLE` definitions for registered tables. |
| `.separator STR` | Changes the list and CSV field separator. |
| `.show` or `.summary` | Prints version, configuration, logging, database, extension, and shell settings. |
| `.socket` | Prints the configured extension socket and active connection. |
| `.tables [PREFIX]` or `.list [PREFIX]` | Lists registered table names, optionally filtered by prefix. |
| `.timeout INTEGER` | Sets SQLite's busy timeout. |
| `.timer ON\|OFF` | Enables or disables CPU and wall-clock timing. |
| `.types SQL` | Displays the result column names and osquery types for a query. |
| `.version` | Prints osquery and SQLite versions. |
| `.width NUM...` | Sets widths used by column mode. |

Command names are matched by prefixes in several cases, but callers should use the documented spellings to avoid ambiguity. Invalid commands and invalid arguments are reported with a suggestion to use `.help`.

## Shell Flags And Startup Paths

The shell declares flags for output and common shortcuts:

- `--csv`, `--json`, `--json_pretty`, `--line`, and `--list` select output behavior.
- `--separator` sets the field separator.
- `--header` controls header display.
- `--pack` runs the named query pack.
- `--L` lists all table names.
- `--A TABLE` runs the equivalent of `.all TABLE`.
- `--connect PATH` selects an extension socket.

Startup selects one primary path:

```mermaid
flowchart TD
    Start["launchIntoShell"] --> Init["Initialize shell state and SQLite"]
    Init --> Shortcut{"Shortcut flag?"}
    Shortcut -->|"--L or --A"| Meta["Run table listing or table selection"]
    Shortcut -->|"--pack"| Pack["Run matching configuration pack"]
    Shortcut -->|"CLI argument"| Argument["Run SQL or dot command"]
    Shortcut -->|"No argument"| Input["Process terminal or standard input"]
    Meta --> Cleanup["Release pretty-print state"]
    Pack --> Cleanup
    Argument --> Cleanup
    Input --> Cleanup
    Cleanup --> Finish["Return shell status"]
```

If a pack name is supplied, `runPack` scans configured packs for an exact name match and executes each scheduled query in that pack. It stops and reports the query name and SQL when a query fails.

## Diagnostics And Error Handling

The shell reports errors at several levels:

- SQL preparation and execution errors are copied from SQLite before statement cleanup.
- Remote extension errors are converted from `Status` objects into printable SQLite allocations.
- Script input includes the source line where a statement began.
- `.bail` determines whether non-interactive processing stops after the first error.
- Ctrl-C sets `seenInterrupt`; interactive input can continue after the interrupt, while stream input exits promptly.
- SQLite log callbacks write error codes and messages to the configured log stream when one is available.

The `.show` command is intentionally diagnostic rather than authoritative configuration management. It reports the active flag file, config and logger plugins, endpoints or paths when applicable, distributed plugin, database plugin and path, registered extensions, socket path, shell formatting settings, and non-default flags.

## Extension Socket Behavior

`.connect PATH` changes the execution route only when no connection is active. The shell updates both prompts with a `[*]` marker and prints the selected socket. `.disconnect` removes the marker and restores local execution. Attempting to connect twice or disconnect without a connection produces an error.

The `.socket` command reports the configured local extension socket independently of whether the shell is currently connected. This is useful when diagnosing extension discovery and connection state without executing a query.

## Platform Considerations

The implementation contains platform-specific paths without changing the shell's user-facing model:

- POSIX systems use `getrusage` and `timeval` for timing.
- Windows uses process `FILETIME` values and configures console input and output for UTF-8 in interactive mode.
- Prompt styling is enabled when `TERM` contains `xterm-256color`; otherwise plain prompts are used.
- Signal handling is installed through `SIGINT` where available.
- The extension, database, registry, filesystem, configuration, and process abstractions remain shared across platforms.

## Operational Guidance

Use the shell interactively when exploring available tables or debugging a query. Begin with `.help`, `.tables`, `.schema`, or `.show` to establish the current environment. Use `.mode csv` or `.mode json` when output will be consumed by another tool, and use `.timer ON` when comparing query execution behavior.

For extension debugging, first inspect `.socket`, then connect with `.connect PATH`, run the query, and disconnect when finished. The shell uses the same result callback for local and remote execution, so changing the connection should not require changing output parsing.

For automation, provide SQL through standard input or a command-line argument and enable `.bail ON` when a first error should stop a script. Keep in mind that SQL is accumulated until SQLite recognizes a complete statement, so a terminating semicolon is required for normal scripted execution.

## Maintenance Notes

Changes to `callback_data` should be reviewed together with every formatter and command that reads or writes its fields. Changes to remote query handling must preserve column ordering because extension rows are reconstructed using the separate `getQueryColumns` response. Changes to `prettyprint_data` should preserve the buffer-clear step after rendering, otherwise results can leak between statements.

The source file is derived from SQLite shell behavior but is integrated with osquery-specific services. When modifying it, validate both local and extension-backed queries, all supported output modes, interactive and piped input, pack execution, and Windows and POSIX timing paths.

## Source Reference

- [Osquery Devtools shell implementation](https://github.com/flamingo-stack/osquery/blob/main/osquery/devtools/shell.cpp)
