# Osquery Tables Applications Vscode

The Osquery Tables Applications Vscode module discovers Visual Studio Code and Visual Studio Code Insiders extensions for users selected by an osquery query context. It locates per-user configuration directories, reads each edition's `extensions.json` inventory, validates the JSON structure, and emits one row for every valid extension entry.

The module is implemented in [`osquery/tables/applications/vscode_extensions.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/applications/vscode_extensions.cpp). Its only listed module component is `ConfDir`, the value type used to identify and de-duplicate a user, configuration path, and Vscode edition combination.

## Purpose and Scope

Osquery Tables Applications Vscode provides inventory data for locally installed Vscode extensions. The implementation focuses on extension metadata already recorded by Vscode rather than inspecting extension packages directly.

The module is responsible for:

- Obtaining user identifiers and home directories from the query context.
- Checking the standard Vscode and Vscode Insiders configuration locations.
- Reading `extensions/extensions.json` from each candidate location.
- Validating the expected JSON shape before extracting values.
- Returning normalized osquery rows with user, edition, identity, version, location, publisher, installation time, and prerelease information.

The module does not install, modify, or remove extensions. It also does not infer extension data from directories when the inventory file is absent or malformed.

## Architecture Overview

The module sits between osquery's table execution layer and the local filesystem. The query context determines which users are examined; the filesystem and JSON utilities provide the inventory input; the table generator converts valid entries into `QueryData` rows.

```mermaid
flowchart TD
    QueryEngine["Osquery query engine"] --> TableGenerator["genVSCodeExtensions"]
    TableGenerator --> UserContext["usersFromContext"]
    UserContext --> ConfigSet["Deduplicated ConfDir set"]
    ConfigSet --> InventoryPath["extensions/extensions.json"]
    InventoryPath --> FileSystem["Filesystem helpers"]
    FileSystem --> JsonParser["JSON parser"]
    JsonParser --> RowBuilder["Extension row builder"]
    RowBuilder --> QueryResults["QueryData results"]
```

### Component Responsibilities

| Component | Responsibility |
| --- | --- |
| `genVSCodeExtensions` | Coordinates user discovery, candidate directory construction, inventory parsing, and result aggregation. |
| `ConfDir` | Groups a user ID, configuration path, and Vscode edition and provides ordering for set-based de-duplication. |
| `usersFromContext` | Supplies the user rows used to scope discovery. It is provided by osquery's table/system utilities. |
| `pathExists` and `readFile` | Check and read candidate inventory files through osquery filesystem utilities. |
| `JSON` | Parses the inventory text and exposes a RapidJSON array for iteration. |
| `genReadJSONAndAddExtensionRows` | Validates each inventory file and maps extension fields into osquery rows. |

## Discovery Model

For every user returned by `usersFromContext`, the module reads the `uid` and `directory` fields. Rows missing either field are ignored. Four candidate configuration directories are generated:

| Vscode edition | Candidate directory relative to the user directory |
| --- | --- |
| `vscode` | `.vscode-server` |
| `vscode` | `.vscode` |
| `vscode_insiders` | `.vscode-server-insiders` |
| `vscode_insiders` | `.vscode-insiders` |

The module then appends `extensions/extensions.json` to each candidate. This supports both local desktop installations and server-oriented installations such as Vscode Remote environments.

```mermaid
flowchart LR
    UserRow["User row"] --> UserFields{{"Has uid and directory?"}}
    UserFields -->|"No"| SkipUser["Skip user"]
    UserFields -->|"Yes"| StandardPaths["Vscode paths"]
    UserFields -->|"Yes"| InsidersPaths["Vscode Insiders paths"]
    StandardPaths --> Inventory["extensions/extensions.json"]
    InsidersPaths --> Inventory
    Inventory --> Exists{{"File exists?"}}
    Exists -->|"No"| SkipPath["Skip path"]
    Exists -->|"Yes"| Read["Read inventory"]
```

### De-Duplication

Candidate directories are inserted into a `std::set<ConfDir>`. `ConfDir::operator<` orders entries by the tuple `(uid, path, vscode_edition)`. Consequently, identical candidates are processed once even if the query context produces duplicate user records or overlapping user information.

The set does not remove distinct paths that happen to refer to the same underlying filesystem location through aliases or symlinks. De-duplication is based on the stored strings and paths, not filesystem canonicalization.

## Inventory Parsing

`genReadJSONAndAddExtensionRows` processes one inventory file at a time:

1. Return immediately when the path does not exist.
2. Read the complete file into a string.
3. Log an informational message and return when the file cannot be read.
4. Parse the content as JSON and require a top-level array.
5. Iterate over the array entries.
6. Require each entry to contain object-valued `identifier`, `metadata`, and `location` members.
7. Extract recognized fields when their types match the expected type.
8. Append the resulting row to `QueryData`.

Invalid entries are skipped independently. A malformed entry does not prevent later entries in the same valid array from being processed.

```mermaid
flowchart TD
    Start["Candidate inventory path"] --> Exists{{"Path exists?"}}
    Exists -->|"No"| ReturnMissing["Return"]
    Exists -->|"Yes"| ReadFile["Read file"]
    ReadFile --> Readable{{"Read succeeded?"}}
    Readable -->|"No"| LogRead["Log informational message and return"]
    Readable -->|"Yes"| ParseJson["Parse JSON"]
    ParseJson --> Array{{"Top-level array?"}}
    Array -->|"No"| LogParse["Log warning and return"]
    Array -->|"Yes"| Entry["Inspect extension entry"]
    Entry --> Shape{{"Required objects present?"}}
    Shape -->|"No"| LogEntry["Log warning and continue"]
    Shape -->|"Yes"| Extract["Extract typed fields"]
    Extract --> Append["Append row"]
    Append --> More{{"More entries?"}}
    LogEntry --> More
    More -->|"Yes"| Entry
    More -->|"No"| Complete["Return results"]
```

## Output Schema

The implementation populates the following columns when the corresponding source value exists and has the expected type. The table schema declaration is not included in the supplied component, so this list describes fields written by the generator rather than asserting additional schema metadata.

| Column | Source JSON location | Expected type | Description |
| --- | --- | --- | --- |
| `uid` | Query-context user row | String | Identifier of the user associated with the inventory. |
| `vscode_edition` | Candidate path selection | String | Either `vscode` or `vscode_insiders`. |
| `name` | `identifier.id` | String | Extension identifier. |
| `uuid` | `identifier.uuid` | String | Extension UUID. |
| `version` | `version` | String | Installed extension version. |
| `path` | `location.path` | String | Filesystem path recorded by Vscode for the extension. |
| `publisher` | `metadata.publisherDisplayName` | String | Publisher display name. |
| `publisher_id` | `metadata.publisherId` | String | Publisher identifier. |
| `installed_at` | `metadata.installedTimestamp` | 64-bit integer | Installation timestamp as recorded in the inventory. |
| `prerelease` | `metadata.isPreReleaseVersion` | Boolean converted to integer | `1` for a prerelease extension and `0` otherwise. |

The required structural members are `identifier`, `metadata`, and `location`, and all three must be JSON objects. The individual output fields are optional: absent fields, or fields with incompatible types, are simply omitted from that row.

## Data Flow and Runtime Behavior

The complete runtime path is:

```mermaid
sequenceDiagram
    participant Engine as Query engine
    participant Generator as Vscode generator
    participant Users as User context
    participant FS as Filesystem
    participant JSON as JSON parser
    participant Results as QueryData
    Engine->>Generator: Execute table generator
    Generator->>Users: Request users from query context
    Users-->>Generator: User IDs and directories
    Generator->>Generator: Build and de-duplicate ConfDir values
    loop Each candidate configuration directory
        Generator->>FS: Check extensions/extensions.json
        alt File is absent
            FS-->>Generator: Path check fails
        else File is readable
            FS-->>Generator: Inventory text
            Generator->>JSON: Parse top-level array
            JSON-->>Generator: Extension entries
            Generator->>Generator: Validate and map each entry
            Generator->>Results: Append normalized row
        end
    end
    Generator-->>Engine: Return QueryData
```

The query context is important for both correctness and cost. The generator does not scan arbitrary home directories; it only constructs paths for users supplied by the context. The amount of work grows with the number of distinct user/path/edition combinations and the number of extension entries in their inventory files.

## Error Handling and Logging

The module uses non-throwing early returns for expected discovery and input failures:

- Missing inventory paths are silently skipped.
- Unreadable files produce an informational log message containing the path.
- Invalid top-level JSON produces a warning containing the path.
- Entries missing required members produce a warning and are skipped.
- Required members with non-object values produce a warning and are skipped.
- Optional fields with incorrect types do not cause a row to be discarded; they remain unset.

This behavior favors partial inventory over failing the complete table query. Operators should interpret an empty result carefully: it can mean that no selected users have a recognized installation, the inventory files are unavailable, or the files contain no valid entries.

## Platform and Installation Considerations

The source uses Boost filesystem paths and osquery's shared filesystem and system-table utilities. The candidate directory names are user-home-relative and are not hard-coded to one operating system. The supplied component does not show platform-specific guards or a separate Windows path strategy.

The implementation recognizes these installation layouts:

- User-local Vscode: `.vscode`
- User-local Vscode Insiders: `.vscode-insiders`
- Server-side Vscode: `.vscode-server`
- Server-side Vscode Insiders: `.vscode-server-insiders`

The inventory must be present at `extensions/extensions.json` under one of those directories. Extensions installed in another location or represented by a different inventory format are outside this component's discovery logic.

## Security and Privacy Considerations

The table can expose user identifiers, extension identifiers, publisher information, installation timestamps, and filesystem paths. Access to query results should therefore follow the deployment's normal osquery authorization and logging controls.

The module reads files selected from user directory values returned by the query context. It does not execute extension code or follow package metadata beyond the inventory JSON. Nevertheless, inventory contents are external input and are treated defensively through type checks and parser validation.

## Maintenance Guidance

Changes to the module should preserve the following invariants:

- Keep `ConfDir` ordering consistent with its equality-by-ordering behavior so set de-duplication remains correct.
- Keep required-object validation before accessing nested JSON members.
- Preserve per-entry fault isolation so one malformed extension does not hide valid entries.
- Match output conversions to the source JSON types, especially the 64-bit installation timestamp and boolean prerelease flag.
- Update the recognized path list if Vscode changes its configuration layout.
- Keep log messages useful without treating an absent optional field as a fatal error.

The supplied module tree identifies `osquery-core`, `osquery-filesystem`, and related table utilities as neighboring osquery components, but no verified documentation files for those modules were generated in this run. Their behavior is therefore referenced by role here rather than through unverified documentation links.

## Source Reference

- [Vscode extension table implementation](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/applications/vscode_extensions.cpp)
