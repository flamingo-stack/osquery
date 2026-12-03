# Shell History

The Shell History sub-module discovers shell history files for users returned by the osquery query context and yields normalized command rows. It supports common Bash and Z shell formats plus macOS Bash session history files.

## Discovery

`genShellHistory` obtains users with `usersFromContext(context)`. For each user containing `uid`, `gid`, and `directory`, it scans the following files relative to the home directory:

- `.bash_history`
- `.zsh_history`
- `.zhistory`
- `.history`
- `.sh_history`
- `.ash_history`

On systems with a `.bash_sessions` directory, it also resolves matching `*.history` files and parses each session file.

## Parsing State

`HistoryState` buffers incomplete input between filesystem read callbacks. It contains the current buffered content, regular expressions for Bash and Z shell timestamps, and the previously observed Bash timestamp.

Bash timestamp lines match `#` followed by digits. The timestamp applies to the next command line. Z shell entries match a colon, optional spaces, a numeric timestamp, a duration, and the command after the semicolon. Lines without a recognized timestamp receive `time` equal to `0`.

Each emitted row contains:

- `uid`: owning user identifier
- `history_file`: source path
- `time`: parsed Unix timestamp, or `0` when unavailable
- `command`: command text without the Z shell metadata prefix

## Streaming Flow

```mermaid
flowchart TD
    Context["Query Context"] --> UserRows["Users With Home Directories"]
    UserRows --> FileSet["Known History Files"]
    FileSet --> Reader["Filesystem Chunk Reader"]
    Reader --> Buffer["HistoryState Buffer"]
    Buffer --> Lines["Complete Lines"]
    Lines --> Timestamp["Bash or Z Shell Timestamp Detection"]
    Timestamp --> Row["Yield Command Row"]
    FileSet --> Sessions["Bash Session History Patterns"]
    Sessions --> Reader
```

## Incremental Reading

`genShellHistoryFromFile` passes a chunk callback to `readFile`. Chunks are appended to `HistoryState::content`; complete newline-delimited records are parsed immediately, while the trailing partial record remains buffered. After the read completes, a final non-empty buffered line is parsed.

Rows are delivered through a `DynamicTableRowHolder` predicate and ultimately the `RowYield` callback. This avoids requiring the caller to build one large `QueryData` object for all users and files.

## Edge Cases

Unreadable files are ignored. Empty history files produce no rows. A Bash timestamp at the end of a file without a following command remains pending and does not create a synthetic command. Commands without timestamps remain visible with a zero timestamp. The file path is preserved so consumers can identify the source of each row.
