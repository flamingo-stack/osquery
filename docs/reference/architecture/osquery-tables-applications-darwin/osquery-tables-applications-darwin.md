# Osquery Tables Applications Darwin

The Osquery Tables Applications Darwin module provides macOS application and browser-extension inventory through property-list inspection. Its implementation discovers legacy browser plug-ins and Safari App Extensions or Web Extensions, associates results with operating-system users, and emits rows in the format expected by osquery virtual tables.

The module is implemented in [`osquery/tables/applications/darwin/browser_plugins.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/applications/darwin/browser_plugins.cpp). The file contains the core data model, filesystem traversal, property-list parsing, user correlation, and row-generation logic for the Darwin application tables.

## Purpose and Scope

Osquery Tables Applications Darwin addresses two related inventory problems on macOS:

- Enumerating browser plug-ins installed globally or within user home directories.
- Enumerating Safari extensions that are packaged inside applications and enabled for individual users through Safari extension registries.

The implementation is deliberately filesystem-based. It reads application bundles and property lists rather than relying on a running Safari process. This makes the results suitable for scheduled queries, but it also means that visibility depends on filesystem permissions and, for sandboxed Safari extension metadata, Full Disk Access.

## Architecture Overview

```mermaid
flowchart TD
    QueryEngine["Osquery Query Engine"] --> Context["QueryContext and User Context"]
    Context --> Browser["Browser Plug-in Generator"]
    Context --> Safari["Safari Extension Generator"]
    Browser --> Filesystem["macOS Filesystem"]
    Safari --> Filesystem
    Filesystem --> Plists["Info.plist and Extension Plists"]
    Plists --> Parser["Property-list Parser"]
    Parser --> Rows["QueryData Rows"]
    Browser --> Rows
    Safari --> Rows
```

The implementation is organized around two generator paths:

1. `genBrowserPlugins` enumerates browser plug-in directories and calls `genBrowserPlugin` for each candidate bundle.
2. `genSafariExtensions` delegates to `genSafariSandboxedExtensions`, which discovers Safari extension bundles and correlates them with per-user extension registries.

Both paths return `QueryData`, the osquery table result type. `QueryContext` supplies constraints and user information, while filesystem and property-list helpers provide platform access.

## Core Component: Sandboxed Extension Data

`SandboxedExtensionData` is the module's intermediate representation for a Safari extension discovered inside an application bundle. It keeps metadata separate from the final `Row` so the same discovered extension can be tested against multiple users.

| Field | Meaning | Source property or value |
| --- | --- | --- |
| `name` | User-facing extension name | `CFBundleDisplayName` |
| `identifier` | Bundle identifier used for correlation | `CFBundleIdentifier` |
| `version` | Short extension version | `CFBundleShortVersionString` |
| `sdk` | Extension metadata or SDK-related version value | `CFBundleInfoDictionaryVersion` |
| `app_path` | Parent application path | Discovered application directory |
| `hr_description` | Human-readable description | `NSHumanReadableDescription` |
| `cf_bundle_version` | Bundle build version | `CFBundleVersion` |
| `ns_hr_copyright` | Human-readable copyright notice | `NSHumanReadableCopyright` |

`SandboxedExtensionsData` is a vector of these entries. The intermediate vector is important because application discovery and user ownership are separate operations: an application bundle may be system-wide, while the extension registry determines which user installed or enabled it.

## Browser Plug-In Inventory

The browser plug-in path is implemented by `genBrowserPlugins` and `genBrowserPlugin`. It covers both system-wide and per-user legacy browser plug-in locations.

### Discovery Locations

The implementation uses the following locations:

- `/Library/Internet Plug-Ins/` for system-wide plug-ins.
- `<user home>/Library/Internet Plug-Ins/` for user-specific plug-ins.
- A `Disabled Plug-Ins` child directory for plug-ins that are present but disabled.

For every candidate directory, the implementation requires `Contents/Info.plist` to exist. Invalid or unreadable candidates are skipped without producing a row.

### Metadata Mapping

The plug-in generator maps property-list keys into table columns:

| Property-list key | Output column |
| --- | --- |
| `WebPluginName` | `name` |
| `CFBundleIdentifier` | `identifier` |
| `CFBundleShortVersionString` | `version` |
| `DTPlatformBuild` | `sdk` |
| `WebPluginDescription` | `description` |
| `CFBundleDevelopmentRegion` | `development_region` |
| `LSRequiresNativeExecution` | `native` |

Each row also contains:

- `uid`, identifying the system scope or owning user.
- `path`, identifying the plug-in bundle directory.
- `disabled`, set to `1` for entries found under `Disabled Plug-Ins` and `0` otherwise.

Boolean property-list values are normalized to the string values `1` and `0` by `jsonBoolAsInt`. If `native` is absent, the implementation defaults it to `0`.

### User and System Scope

The generator treats `uid` as a meaningful constraint:

- When `uid` is absent or does not exclude `0`, it scans the system plug-in directory and emits rows with `uid = 0`.
- It obtains user records through `usersFromContext` and scans each user's equivalent plug-in directory when both `uid` and `directory` are available.

This allows a query to avoid unnecessary user traversal when it includes a user constraint. The system scan is intentionally separate from the user scan because system-available plug-ins do not belong to one specific user.

## Safari Extension Inventory

Safari extensions are handled by `genSafariSandboxedExtensions`. The implementation supports both Safari App Extensions and Safari Web Extensions, but it only emits entries that are associated with Safari's extension point.

### Application Discovery

The generator performs these steps:

1. Obtain users from the query context. If no user context is available, return no rows.
2. Confirm that `/Applications/` exists.
3. Enumerate application directories below `/Applications/`.
4. Exclude paths containing `/Xcode.app` or `/Safari.app`.
5. Resolve the pattern `/Contents/PlugIns/%.appex/Contents/Info.plist` within each application.
6. Parse each property list and retain only entries whose `NSExtensionPointIdentifier` contains `com.apple.Safari`.

The exclusion list prevents the implementation from treating extensions embedded in Xcode or Safari itself as independently installed application extensions.

### User Correlation

After collecting extension metadata, the implementation checks each user under `/Users`. For each user it reads, when accessible:

- `<user home>/Library/Containers/com.apple.Safari/Data/Library/Safari/AppExtensions/Extensions.plist`
- `<user home>/Library/Containers/com.apple.Safari/Data/Library/Safari/WebExtensions/Extensions.plist`

An extension is associated with a user when either registry contains an entry whose key contains the extension's bundle identifier. Matching rows contain:

- `uid`
- `name`
- `identifier`
- `version`
- `sdk`
- `path`
- `bundle_version`
- `copyright`
- `description`

Users whose directory does not begin with `/Users` are skipped. Empty user identifiers and directories are also rejected.

## Property-List Parsing and Error Handling

The module uses two parsing patterns:

- `parsePlist` parses a property list from a known file path for browser plug-ins.
- `readFile` followed by `parsePlistContent` reads and parses Safari extension registry and bundle metadata content.

`getPtreeFromPlist` performs the common readability, file-read, and parse checks for Safari data. Failure is handled as an absent or unusable record:

- An unreadable or invalid plist does not produce a Safari extension entry.
- A missing `NSExtension` node disqualifies a candidate from Safari extension processing.
- A non-Safari extension point is ignored.
- Missing optional metadata becomes an empty string through property-tree defaults.

The Safari path logs property-tree parsing failures with the affected path. The browser plug-in path continues safely when a candidate does not contain a valid `Info.plist`.

## Data Flow

```mermaid
flowchart LR
    Constraint["Query Constraints"] --> Scope["Resolve System or User Scope"]
    Scope --> Paths["Build macOS Paths"]
    Paths --> Candidates["Enumerate Bundle Candidates"]
    Candidates --> Read["Read Info.plist or Extension Registry"]
    Read --> Validate["Validate Bundle and Safari Identity"]
    Validate --> Correlate["Correlate User and Extension Identifier"]
    Correlate --> Normalize["Normalize Values"]
    Normalize --> Result["Emit QueryData Rows"]
```

For browser plug-ins, correlation is primarily scope assignment: the row receives either the system identifier `0` or the user identifier from the query context. For Safari extensions, correlation is identifier-based and occurs after global application discovery.

## Component Interaction

```mermaid
sequenceDiagram
    participant Engine as Query Engine
    participant Generator as Darwin Table Generator
    participant Users as User Context
    participant FS as Filesystem Helpers
    participant Plist as Property-list Parser

    Engine->>Generator: Request table rows
    Generator->>Users: Resolve constrained users
    Users-->>Generator: UID and home directory records
    Generator->>FS: Enumerate application or plug-in directories
    FS-->>Generator: Candidate paths
    Generator->>Plist: Parse bundle metadata
    Plist-->>Generator: Property-tree values
    Generator->>FS: Read user extension registries
    FS-->>Generator: Registry content
    Generator->>Plist: Parse registry content
    Plist-->>Generator: Extension identifiers
    Generator-->>Engine: QueryData rows
```

## Process Flows

### Browser Plug-In Processing

```mermaid
flowchart TD
    Start["Start Browser Plug-in Scan"] --> SystemCheck{{"System UID Requested?"}}
    SystemCheck -->|"Yes"| SystemScan["Scan System Plug-in Directory"]
    SystemCheck -->|"No"| UserScan["Resolve User Directories"]
    SystemScan --> UserScan
    UserScan --> Candidate["Inspect Candidate Directory"]
    Candidate --> InfoCheck{{"Contents/Info.plist Exists?"}}
    InfoCheck -->|"No"| Next["Skip Candidate"]
    InfoCheck -->|"Yes"| Parse["Parse Plug-in Metadata"]
    Parse --> Disabled["Mark Disabled Scope if Applicable"]
    Disabled --> Emit["Emit Plug-in Row"]
    Next --> Finish["Continue or Finish"]
    Emit --> Finish
```

### Safari Extension Processing

```mermaid
flowchart TD
    SafariStart["Start Safari Extension Scan"] --> UserContext{{"User Context Available?"}}
    UserContext -->|"No"| SafariStop["Return No Rows"]
    UserContext -->|"Yes"| Apps["Enumerate /Applications"]
    Apps --> Exclude["Exclude Xcode and Safari"]
    Exclude --> PlistPaths["Resolve .appex Info.plist Paths"]
    PlistPaths --> SafariCheck{{"Safari Extension Point?"}}
    SafariCheck -->|"No"| MoreApps["Continue Discovery"]
    SafariCheck -->|"Yes"| Store["Store Sandboxed Extension Data"]
    Store --> Registry["Read User App and Web Extension Registries"]
    Registry --> Match{{"Identifier Matches?"}}
    Match -->|"No"| MoreUsers["Continue User Processing"]
    Match -->|"Yes"| SafariRow["Emit User-Scoped Row"]
    SafariRow --> MoreUsers
    MoreApps --> MoreUsers
    MoreUsers --> SafariEnd["Finish"]
```

## Dependencies and Platform Services

The source file depends on the following osquery and platform-facing facilities:

| Dependency | Responsibility in this module |
| --- | --- |
| `QueryContext`, `QueryData`, and `Row` | Receive constraints and construct table output. |
| `usersFromContext` | Supply user identifiers and home directories. |
| Filesystem helpers | Check readability and existence, enumerate directories, resolve file patterns, and read files. |
| Darwin property-list utilities | Convert plist files and content into property trees. |
| `tryTo<bool>` | Normalize boolean metadata into osquery's string-valued row representation. |
| Boost filesystem and string algorithms | Represent paths and perform identifier or path matching. |
| Osquery logging | Record Safari property-tree parsing failures. |

The module does not maintain a persistent cache or background subscription. Each table request performs the relevant filesystem discovery and parsing work for that request.

## Query Behavior and Operational Considerations

### User Constraints

User-aware queries should provide a useful user constraint when possible. The browser plug-in generator uses the `uid` constraint to decide whether to scan the system scope and uses the query's user context to scan user directories. Safari extension discovery requires user context because its final output is user-associated.

### Permissions and Full Disk Access

The Safari implementation explicitly documents a Full Disk Access requirement. Without sufficient permissions, reads of application bundles or Safari container registries can fail, resulting in missing rows rather than fabricated partial records. Deployments should grant the osquery process the permissions required to inspect the target paths if complete inventory is expected.

### Missing and Malformed Metadata

Metadata fields are optional in the source implementation. A missing key generally produces an empty string, while missing files, unreadable files, malformed property lists, and non-matching extension points cause the candidate to be skipped. Consumers should therefore treat empty metadata and absent rows as normal outcomes of filesystem state or permission boundaries.

### Performance

The implementation performs directory enumeration and property-list parsing synchronously during table generation. The main cost drivers are:

- The number of application bundles below `/Applications/`.
- The number of `.appex` bundles and property lists.
- The number of users supplied by the query context.
- The number and size of per-user Safari extension registries.

Restricting queries by user scope and avoiding unnecessarily frequent full inventory queries can reduce filesystem work.

## Maintenance Guidance

Changes to this module should preserve the following invariants:

- Keep output values compatible with osquery's string-based `Row` representation.
- Preserve `uid = 0` for system-wide browser plug-ins unless the table contract changes.
- Keep disabled browser plug-ins distinguishable through the `disabled` column.
- Validate Safari extension identity using `NSExtensionPointIdentifier` rather than treating every `.appex` bundle as a Safari extension.
- Correlate Safari extension rows with both App Extension and Web Extension registries.
- Avoid assuming that a readable application bundle implies that its user registry is readable.
- Treat path and plist failures as recoverable discovery failures rather than allowing one malformed candidate to abort the complete scan.

The primary implementation surface is the `SandboxedExtensionData` structure and the helper functions in `browser_plugins.cpp`, especially the browser plug-in generator, Safari extension discovery routine, plist parsing helper, and user-correlation routine.

## Summary

Osquery Tables Applications Darwin is a macOS inventory module built around on-demand filesystem discovery. It reports legacy browser plug-ins by reading bundle metadata and reports Safari extensions by combining application-bundle metadata with per-user Safari registries. Its central intermediate type, `SandboxedExtensionData`, separates extension discovery from user correlation, allowing the same application-level metadata to be evaluated for each relevant user while preserving clear handling for permissions, malformed metadata, disabled plug-ins, and unsupported extension types.
