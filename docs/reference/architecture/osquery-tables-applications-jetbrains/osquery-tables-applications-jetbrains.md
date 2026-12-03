# Osquery Tables Applications Jetbrains

The Osquery Tables Applications Jetbrains module inventories JetBrains IDE plugins for each user known to the query context. It traverses platform-specific JetBrains product directories, reads plugin archives, extracts `META-INF/plugin.xml`, and emits normalized rows containing the product, user identifier, plugin location, name, vendor, and version.

The implementation is centered in `osquery/tables/applications/jetbrains_plugins.cpp`. Its four core data structures support archive extraction and plugin metadata parsing: `FileData`, `PluginAttributes`, `archive`, and `archive_entry`.

## Purpose And Scope

The Osquery Tables Applications Jetbrains module provides application inventory data for JetBrains plugins installed in user-specific product directories. It handles two supported plugin layouts:

- A plugin represented directly by a JAR file.
- A plugin represented by a directory containing a `lib` directory with one or more JAR files and bundled dependencies.

The module is read-only. It does not install, modify, or remove plugins. It skips plugin artifacts when no readable `plugin.xml` can be found.

## Architecture Overview

The module combines osquery table APIs, user discovery, filesystem traversal, platform selection, archive parsing, and lightweight XML extraction.

```mermaid
flowchart TD
    QueryContext["Query Context"] --> UserDiscovery["User Discovery"]
    UserDiscovery --> PlatformSelection["Platform Path Selection"]
    PlatformSelection --> DirectoryTraversal["JetBrains Directory Traversal"]
    DirectoryTraversal --> ArchiveHandling["JAR Archive Handling"]
    ArchiveHandling --> MetadataParsing["plugin.xml Metadata Parsing"]
    MetadataParsing --> RowGeneration["Query Row Generation"]
    RowGeneration --> QueryResults["JetBrains Plugin Rows"]
    ArchiveHandling --> LibArchive["libarchive"]
    DirectoryTraversal --> Filesystem["osquery Filesystem Utilities"]
    RowGeneration --> TableCore["osquery Table Core"]
```

### Component Responsibilities

| Component | Responsibility |
| --- | --- |
| `genJetBrainsPlugins` | Coordinates user iteration, UID conversion, platform selection, and result generation. |
| `genPlugins` | Traverses product paths, identifies direct JAR plugins and plugin directories, and constructs result rows. |
| `FileData` | Carries the archive path and extracted byte content for a target file. |
| `extractSpecificFileFromArchive` | Opens an archive, searches entries, and reads the requested entry into memory. |
| `getPluginXMLFile` | Selects the platform-appropriate `META-INF/plugin.xml` path and extracts it from a JAR. |
| `PluginAttributes` | Stores the plugin name, vendor, and version parsed from XML. |
| `parsePluginXml` | Extracts the supported metadata tags from XML content. |
| `attributesFromJar` | Converts a JAR into optional plugin attributes, returning no value when metadata is unavailable. |
| `fileNameIsLikeVersionedLibraryName` | Identifies library names with numeric or milestone-like suffixes for ordering. |
| `putMoreLikelyPluginJarsFirst` | Orders bundled JARs heuristically so the likely metadata-bearing JAR is examined first. |

## Query And Data Flow

The query starts with users supplied by the osquery query context. Each user must provide both a `uid` and a home-directory `directory`. The UID is parsed as a signed 64-bit integer before any rows are generated.

```mermaid
sequenceDiagram
    participant Query as Query Engine
    participant Table as JetBrains Table
    participant Users as User Context
    participant FS as Filesystem Utilities
    participant Archive as libarchive
    participant Parser as XML Parser

    Query->>Table: Request plugin inventory
    Table->>Users: Retrieve users from context
    Users-->>Table: UID and home directory
    Table->>Table: Select platform path list
    Table->>FS: Resolve product and plugin paths
    FS-->>Table: JAR files and plugin directories
    Table->>Archive: Open candidate JAR
    Archive-->>Table: META-INF/plugin.xml content
    Table->>Parser: Parse name, vendor, and version
    Parser-->>Table: Plugin attributes
    Table-->>Query: Emit one normalized row
```

### User Processing

For every user returned by `usersFromContext(context)`:

1. The implementation verifies that `uid` and `directory` fields exist.
2. It converts the UID from text using `tryTo<int64_t>` with base 10.
3. Invalid UIDs are logged as errors and excluded from processing.
4. The operating system selects one of the platform-specific product path maps:
   - Windows uses `kWindowsPathList`.
   - macOS uses `kMacOsPathList`.
   - Other supported platforms use `kLinuxPathList`.
5. The selected relative paths are appended to the user directory using the platform path separator.

The actual path values are defined in `jetbrains_plugins.h` and are intentionally not duplicated here. This keeps the operational description aligned with the source of truth for supported JetBrains product locations.

## Plugin Discovery

For every product path, `genPlugins` calls `resolveFilePattern` and processes each matching plugin location. Discovery has two branches.

### Direct JAR Plugins

A direct plugin location is inspected as a directory of files. Each file is treated as a candidate archive and passed to `attributesFromJar`. A candidate is accepted only when `plugin.xml` can be extracted and has been read into memory.

The output path for this form is the JAR file path itself.

### Plugins With Bundled Dependencies

A plugin directory may contain a `lib` directory holding the plugin JAR and additional libraries. The implementation lists the files under `lib`, orders them with `putMoreLikelyPluginJarsFirst`, and tries each file until one contains `plugin.xml`.

The ordering is a heuristic adapted from IntelliJ Community Edition code. It favors:

1. Non-resource JAR names over names beginning with `resources`.
2. Names without numeric or milestone-like suffixes over versioned library names.
3. Names beginning with the plugin directory name.
4. Names that do not end with `-idea.jar`.
5. Names other than `database-plugin.jar`.
6. Shorter filenames when the earlier rules are equivalent.

The output path for this form is the plugin directory path, rather than the metadata-bearing JAR path.

```mermaid
flowchart TD
    Start["Product Path"] --> Resolve["Resolve Matching Plugin Paths"]
    Resolve --> Files["List Files"]
    Files --> Direct["Direct JAR Candidates"]
    Direct --> DirectXml["Extract plugin.xml"]
    Resolve --> Dirs["Plugin Directories"]
    Dirs --> Lib["List lib Files"]
    Lib --> Sort["Sort Candidate JARs"]
    Sort --> BundledXml["Try Each JAR for plugin.xml"]
    DirectXml --> Found{{"Metadata Found?"}}
    BundledXml --> Found
    Found -->|"Yes"| Attributes["Parse Attributes"]
    Found -->|"No"| Skip["Log and Skip"]
    Attributes --> Row["Append Query Row"]
```

## Archive Extraction

`extractSpecificFileFromArchive` uses libarchive to read the requested entry from an archive:

1. A new archive reader is allocated.
2. All available archive formats and filters are enabled.
3. A scope guard guarantees that the reader is released.
4. The archive is opened with a 10 KB buffer.
5. Entries are visited until the normalized archive path matches the target path.
6. Matching data blocks are appended to `FileData::content`.
7. Nonmatching entries are skipped.
8. Open, read, and close failures are reported through verbose logging.

The scope guard is important because early returns are used for archive-open failures and because archive resources must be released on both successful and unsuccessful searches.

The target path is platform-specific:

- Windows uses `META-INF\\plugin.xml`.
- Non-Windows platforms use `META-INF/plugin.xml`.

The archive entry path is compared with a filesystem path representation rather than by raw string comparison. This accommodates the platform-specific separator selected by the implementation.

## Plugin Metadata Parsing

`PluginAttributes` contains three fields:

| Field | Source element | Meaning |
| --- | --- | --- |
| `name` | `name` | Display name of the plugin. |
| `vendor` | `vendor` | Plugin author or vendor text. Optional vendor attributes such as URL and email are not emitted. |
| `version` | `version` | Plugin version as declared by JetBrains metadata. |

`parsePluginXml` first checks whether each expected opening tag occurs, then delegates extraction to `getContentFromTag`. The tag helper uses a regular expression that captures text between the opening and closing tags, including multiline content.

This is intentionally a narrow parser. It does not construct a general XML document model and does not expose arbitrary plugin configuration, vendor attributes, dependencies, descriptions, or compatibility declarations.

```mermaid
flowchart LR
    Xml["plugin.xml Bytes"] --> Text["XML Text"]
    Text --> Name["name Element"]
    Text --> Vendor["vendor Element"]
    Text --> Version["version Element"]
    Name --> Attrs["PluginAttributes"]
    Vendor --> Attrs
    Version --> Attrs
    Attrs --> Output["Row Fields"]
```

## Result Schema

Each accepted plugin produces one row with the following fields:

| Column | Value | Notes |
| --- | --- | --- |
| `product_type` | Product name derived from the `JetBrainsProductType` value | Resolved through `kProductTypeToString`. |
| `uid` | User UID as a 64-bit integer | Comes from the query context. |
| `path` | JAR path or plugin directory path | Depends on the plugin layout. |
| `name` | Parsed plugin name | Empty if the tag is present but has no content. |
| `vendor` | Parsed vendor text | Vendor URL and email attributes are not included. |
| `version` | Parsed plugin version | Preserves the value declared in `plugin.xml`. |

Rows are appended to a `QueryData` result set and returned by `genJetBrainsPlugins`.

## Error Handling And Skip Behavior

The module favors continuing inventory over failing the complete query:

- Users without a UID or directory are ignored.
- Invalid UID text produces an error log and skips that user.
- An archive that cannot be opened produces a verbose log and yields no file data.
- A missing `plugin.xml` causes the candidate JAR to be rejected.
- A bundled plugin is skipped only after all JARs in its `lib` directory fail to provide `plugin.xml`.
- Archive read problems are logged at verbose level after block processing.

Consequently, the absence of a row can mean that the plugin is not present, its product path was not discovered, its metadata archive could not be read, or its metadata file was not found.

## Platform Behavior

The platform abstraction affects both discovery and archive lookup:

- Product directories come from the platform-specific path map.
- User paths and product paths are joined with `\\` on Windows and `/` elsewhere.
- The `plugin.xml` archive entry uses a Windows separator on Windows and a slash on other platforms.
- Product names remain platform-independent because they are derived from the shared product-type mapping.

The module is therefore portable at the table layer while retaining platform-specific knowledge only where filesystem conventions require it.

## Dependencies And Integration

The implementation integrates with these source-level dependencies:

- **osquery table core**: Supplies `QueryContext`, `QueryData`, `Row`, SQL value helpers, and user-context access.
- **osquery filesystem utilities**: Supplies file-pattern resolution and directory/file enumeration.
- **osquery system utilities**: Supplies user-related context helpers used to enumerate accounts.
- **osquery platform utilities**: Supplies runtime platform detection.
- **osquery conversion utilities**: Supplies checked UID conversion through `tryTo`.
- **osquery scope guard**: Ensures archive reader cleanup.
- **Boost filesystem and string algorithms**: Supports path handling and case-insensitive filename comparisons.
- **C++ regular expressions**: Extracts selected XML element content.
- **libarchive**: Reads JAR archive entries and their data blocks.
- **osquery logging**: Reports invalid UIDs, archive failures, missing metadata, and cleanup problems.

At the table boundary, the module consumes user identity data and filesystem state, and produces SQL-compatible inventory rows. It does not depend on network access or a persistent database for plugin metadata.

```mermaid
flowchart TD
    UserState["User Identity And Home Directories"] --> JetBrains["Osquery Tables Applications Jetbrains"]
    FileState["JetBrains Product And Plugin Files"] --> JetBrains
    Platform["Runtime Platform"] --> JetBrains
    JetBrains --> Inventory["SQL Plugin Inventory"]
    ArchiveLib["libarchive"] --> JetBrains
    TableApi["osquery Table API"] --> JetBrains
```

## Operational Considerations

### Performance

The query may inspect multiple users, product locations, plugin directories, and JAR files. Bundled plugins can require trying several JARs before finding the metadata-bearing archive. The filename ordering heuristic reduces unnecessary archive reads but does not eliminate them.

### Metadata Completeness

The result is limited to metadata available in `plugin.xml`. A plugin that has unusual XML formatting, lacks one of the supported elements, or stores metadata outside the expected archive entry may produce partially populated fields or be skipped.

### Security And Trust Boundaries

The module reads files available to the osquery process and parses their contents as text. It does not execute plugin code. Archive contents are read through libarchive, and archive readers are released with a scope guard.

## Maintenance Guidance

Changes to this module should preserve the following invariants:

1. Every archive reader is released on all return paths.
2. User-specific rows retain the originating UID.
3. Platform-specific separators remain consistent between product traversal and archive-entry lookup.
4. Direct JAR and bundled plugin-directory layouts continue to be handled separately.
5. Missing metadata skips only the affected candidate or plugin, not the entire query.
6. Any new output field is populated consistently for both plugin layouts.
7. The JetBrains plugin metadata contract is updated alongside parser changes.

The authoritative implementation is [jetbrains_plugins.cpp](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/applications/jetbrains_plugins.cpp). For JetBrains metadata semantics, the source comments reference the JetBrains [plugin configuration file documentation](https://plugins.jetbrains.com/docs/intellij/plugin-configuration-file.html) and [Marketplace semantic-versioning documentation](https://plugins.jetbrains.com/docs/marketplace/semver.html).
