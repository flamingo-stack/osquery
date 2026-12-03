# Plugins Config

## Overview

The Plugins Config module is the built-in configuration integration layer for osquery. It supplies configuration from the local filesystem, transforms configuration sections into runtime state, and provides a controlled mechanism for plugins and extensions to request configuration refreshes.

The module contains two plugin families:

- The filesystem configuration provider, implemented by `FilesystemConfigPlugin`, reads the primary configuration file and optional fragment files.
- Configuration parser plugins interpret selected top-level keys such as `decorators`, `events`, `file_paths`, `options`, and `views`.
- `UpdateConfigPlugin` is a special provider used to chain asynchronous configuration updates back to the osquery core.

The implementation is registered through osquery's plugin registry. The parser implementations are internal `config_parser` plugins, while the filesystem and update implementations are `config` plugins.

## Architecture Overview

```mermaid
flowchart TD
    ConfigManager["Config Manager"] --> ConfigRegistry["Config Plugin Registry"]
    ConfigRegistry --> Filesystem["Filesystem Config Plugin"]
    ConfigRegistry --> Update["Update Config Plugin"]
    Filesystem --> MainFile["Primary JSON File"]
    Filesystem --> Fragments["Sorted .d Configuration Fragments"]
    ConfigManager --> ParserRegistry["Config Parser Registry"]
    ParserRegistry --> Decorators["Decorators Parser"]
    ParserRegistry --> Events["Events Parser"]
    ParserRegistry --> FilePaths["File Paths Parser"]
    ParserRegistry --> Options["Options Parser"]
    ParserRegistry --> Views["Views Parser"]
    Decorators --> SQL["SQL Engine"]
    FilePaths --> SQL
    Views --> SQL
    Options --> Flags["Runtime Flags and Logger"]
    FilePaths --> Files["File Event Configuration"]
    Views --> Database["Persistent Query Database"]
```

At a high level, configuration flows from a provider into the core configuration manager. The manager dispatches each relevant top-level object to the parser registered for that key. Parsers may retain normalized JSON, mutate core configuration state, execute SQL, update flags, or schedule data used by other runtime subsystems.

## Configuration Lifecycle

```mermaid
sequenceDiagram
    participant Core as "Config Manager"
    participant Provider as "Filesystem Provider"
    participant Parser as "Config Parser Registry"
    participant Runtime as "Runtime Subsystems"

    Core->>Provider: Request configuration
    Provider->>Core: Return source to JSON content map
    Core->>Parser: Dispatch each configuration source
    Parser->>Parser: Validate and normalize recognized keys
    Parser->>Runtime: Apply flags, paths, decorators, events, and views
    Runtime-->>Core: Return status and updated runtime state
```

A configuration refresh is source-aware. The source name is passed to parser updates so state associated with a removed or replaced source can be cleared before the new values are applied. This is especially important for file paths and decorators, which maintain indexes keyed by configuration source.

## Filesystem Configuration Provider

### FilesystemConfigPlugin

`FilesystemConfigPlugin` in `plugins/config/filesystem_config.cpp` is registered as the `filesystem` implementation of the `config` registry.

Its behavior is controlled by the CLI flag `config_path`. The default path is `osquery.conf` below `OSQUERY_HOME`, with the path normalized for the host platform.

`genConfig` performs these steps:

1. Verifies that `config_path` is a regular file.
2. Expands the fragment pattern `config_path.d/%.conf`.
3. Sorts fragment paths lexicographically for deterministic precedence.
4. Appends the primary configuration file after the fragments.
5. Reads each readable file into a map keyed by its path.
6. Returns an error status when the primary file does not exist.

Unreadable fragment files are skipped after the file pattern has been resolved. The provider therefore preserves the contents of valid sources while allowing an individual optional fragment to be unavailable.

### Pack Loading

`genPack` supports both single-pack and multi-pack requests.

- For a normal pack name, the value must identify a regular file and its contents are returned directly.
- For the special name `*`, the value is treated as a file pattern. Each matching file is parsed as JSON, comments are stripped, and the resulting property trees are inserted under the stem of the source filename.
- Invalid or unreadable multi-pack files are logged and skipped.
- An empty assembled multi-pack returns a failure status.

The multi-pack result is serialized as a JSON object, allowing file-backed packs to behave like embedded configuration packs.

## Configuration Parser Plugins

### Decorators Parser

`DecoratorsConfigParserPlugin` handles the `decorators` key. Decorators are SQL queries whose first returned row contributes column/value pairs to result or status metadata.

The parser supports three execution points:

- `load`: execute when a source is loaded or refreshed.
- `always`: execute before each applicable query operation.
- `interval`: execute when the supplied interval, expressed in seconds, divides the current time.

The parser stores query lists by source and stores computed values in a source-indexed decoration map. Configuration and computed values have separate read/write locks, allowing decoration retrieval and configuration refreshes to be coordinated independently.

The `disable_decorators` flag disables execution and retrieval. The `decorations_top_level` flag is declared alongside the parser's configuration controls and identifies the supported top-level decoration output mode.

Configuration requirements and safeguards include:

- The `decorators` value must be a JSON object.
- Interval keys must resolve to a multiple of 60 seconds.
- Interval values must be arrays of query strings.
- Queries returning multiple rows are accepted, but only the first row is used and a warning is logged.
- Duplicate column names across decorator queries have undefined overwrite behavior.
- Decorator execution is skipped in fuzzing builds.

Refreshing a source first removes its configured query lists and computed values, then installs the new definitions and immediately runs its load decorators.

### Events Parser

`EventsConfigParserPlugin` handles the `events` key. It keeps the events object in the parser's normalized data document under the same key.

The parser does not interpret individual event subscriptions. Instead, it preserves the configuration shape for the event subsystem, while the events and event-table modules consume the normalized result later in the configuration lifecycle.

### File Paths Parser

`FilePathsConfigParserPlugin` handles four keys:

- `file_paths`
- `file_paths_query`
- `file_accesses`
- `exclude_paths`

For `file_paths`, each category maps to an array of path patterns. Empty patterns and non-string values are ignored. Glob wildcards are normalized before the paths are added to the central configuration object for the source.

For `file_paths_query`, each category maps to SQL statements. Every successful row must contain a `path` column. Returned paths are normalized and registered under the category. SQL failures and missing path columns are logged as errors. Query-driven path updates are disabled in fuzzing builds.

For `file_accesses`, category names are accumulated per source. The parser then rebuilds the normalized `file_accesses` array from the set of categories currently referenced by all sources.

For `exclude_paths`, category-to-path arrays are copied into the parser's `exclude_paths` object. These exclusions are retained as normalized configuration data for downstream file-event filtering.

Every update begins by removing the source's previously registered files and access categories. This prevents stale paths from surviving a configuration refresh.

### Options Parser

`OptionsConfigParserPlugin` handles the `options` object and applies its values to osquery flags.

Supported JSON values are converted to flag strings as follows:

- Strings are used unchanged.
- Booleans become `true` or `false`.
- Integers and other numeric values are converted to decimal text.
- Arrays and objects are serialized back to JSON.

Unknown or invalid flags are rejected with a warning. Names beginning with `custom_` are allowed as custom options even when they are not registered flags. CLI-only flags are not changed through configuration and produce a warning instructing the operator to use startup arguments or a flagfile.

Changes to verbosity-related options trigger logger reconfiguration through `setVerboseLevel`. The parser merges new options with its existing normalized options object, so a source update contributes to the current options document rather than discarding unrelated entries.

### Views Parser

`ViewsConfigParserPlugin` handles the `views` object, where each property maps a view name to a SQL query.

The parser uses the persistent query database with the `config_views.` prefix to track the last query associated with each configured view. During an update it:

1. Enumerates previously stored configured views.
2. Compares each incoming query with the persisted query.
3. Drops and recreates views whose definitions changed.
4. Creates new views on startup or when no matching definition exists.
5. Drops views absent from the new configuration and removes their database records.

Non-string and empty query definitions are ignored. SQL errors are logged without preventing the remaining views from being processed. View execution is bypassed in fuzzing builds, while the parser still follows the configuration shape.

## Asynchronous Configuration Updates

### UpdateConfigPlugin

`UpdateConfigPlugin` is registered as the `update` implementation of the `config` registry. It does not generate configuration itself and returns the status message `Unused` when called directly.

Its purpose is architectural: extension or plugin code can call `Config::update`, and the configuration layer determines whether the registry is external. When an extension is involved, the registry can route a missing `config/update` request back to the core process. This permits plugin-initiated asynchronous configuration changes without requiring every extension plugin to implement registry call chaining manually.

## State and Concurrency Model

The module combines transient parser documents with state owned by other osquery subsystems:

- Filesystem configuration is represented as a source-to-content map for the current refresh.
- Decorator query definitions are protected by a configuration mutex, while computed decorator values use a separate mutex.
- File path registrations are delegated to the central `Config` object and are removed by source before replacement.
- View definitions are persisted in the query database so unchanged views can avoid unnecessary recreation.
- Runtime options are applied through the flag subsystem and can immediately affect logging behavior.

The source argument passed to parser updates is the primary isolation boundary. Parsers that maintain mutable state must clear the source's previous contribution before applying new values.

## Error Handling and Diagnostics

The module follows osquery's `Status`-based error model. Typical failures include a missing primary configuration file, an invalid pack path, an empty multi-pack, malformed decorator structure, invalid decorator intervals, SQL errors, and unknown configuration flags.

Diagnostics use osquery logging macros. Warnings generally identify malformed optional configuration or skipped files, while errors identify SQL execution or path-query failures that prevent a requested operation from completing.

## Platform and Build Considerations

The module is shared across supported platforms. Filesystem path handling uses Boost filesystem abstractions and preferred separators, while the generated configuration content remains JSON. Fuzzing builds intentionally suppress SQL execution for decorators and file-path queries, and suppress view DDL operations, reducing side effects during parser testing.

## Component Inventory

| Source | Component | Responsibility |
| --- | --- | --- |
| `plugins/config/filesystem_config.cpp` | `FilesystemConfigPlugin` | Reads the primary configuration file, fragments, and packs. |
| `plugins/config/parsers/decorators.cpp` | `DecoratorsConfigParserPlugin` | Stores and executes SQL-backed result decorators. |
| `plugins/config/parsers/events_parser.cpp` | `EventsConfigParserPlugin` | Normalizes the `events` configuration object. |
| `plugins/config/parsers/file_paths.cpp` | `FilePathsConfigParserPlugin` | Registers path patterns, query-derived paths, access categories, and exclusions. |
| `plugins/config/parsers/options.cpp` | `OptionsConfigParserPlugin` | Converts configuration options into runtime flag updates. |
| `plugins/config/parsers/views.cpp` | `ViewsConfigParserPlugin` | Creates, updates, persists, and removes configured SQL views. |
| `plugins/config/update.cpp` | `UpdateConfigPlugin` | Provides the registry hop for asynchronous core configuration updates. |

## Operational Summary

A complete configuration refresh therefore combines deterministic file discovery with key-specific runtime application. The filesystem provider establishes the available sources, the parser registry dispatches recognized sections, and each parser owns the lifecycle rules for the state it controls. This separation lets new configuration sections be added as internal parser plugins without changing the filesystem provider or the core configuration acquisition path.
