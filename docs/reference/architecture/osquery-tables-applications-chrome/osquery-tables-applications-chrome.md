# Osquery Tables Applications Chrome

The **Osquery Tables Applications Chrome** module provides the shared discovery and normalization logic used by osquery tables that inspect Chrome-based browser profiles and extensions. It discovers browser profiles for each local user, captures profile configuration and extension manifests, parses the captured data, localizes manifest properties, and exposes a normalized in-memory model for table-generation code.

The module is implemented by the Chrome utility header and source file:

- [`utils.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/applications/chrome/utils.h) defines the browser taxonomy, snapshots, normalized profile model, parsing helpers, and conversion APIs.
- [`utils.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/applications/chrome/utils.cpp) implements platform-specific path discovery, filesystem capture, JSON parsing, extension normalization, localization, and identifier computation.

The supplied module tree contains no child sub-modules for this module. The two implementation files form one cohesive pipeline rather than independent feature areas.

## Purpose And Scope

The module addresses the variability of Chromium-family browser installations without requiring each consuming table to understand filesystem layouts or Chrome preference formats. Its responsibilities are to:

- Recognize supported browser variants through `ChromeBrowserType`.
- Locate candidate profiles for users selected by the query context.
- Read `Preferences`, `Secure Preferences`, and extension `manifest.json` files.
- Distinguish extensions referenced by profile preferences from extensions found on disk but not referenced there.
- Convert parsed JSON into stable profile and extension structures.
- Extract selected manifest and profile properties.
- Resolve localized manifest strings when locale data is available.
- Extract content-script JavaScript and match patterns.
- Convert WebKit timestamps to Unix timestamps.
- Derive a Chrome extension identifier from a manifest `key`.

It does not itself define a SQL table schema in the supplied source. Instead, it supplies the data model and functions from which table implementations can construct rows.

## Architecture Overview

The processing pipeline has four broad stages: constrained user discovery, platform-aware profile discovery, snapshot capture, and normalization.

```mermaid
flowchart LR
    QueryContext["Query Context"] --> Users["User Information"]
    Users --> Paths["Browser Profile Paths"]
    Paths --> Snapshot["Profile Snapshot"]
    Snapshot --> Parse["JSON And Manifest Parsing"]
    Parse --> Normalize["Normalized Chrome Profiles"]
    Normalize --> Tables["Consuming Osquery Tables"]

    subgraph discovery["Discovery And Capture"]
        Users
        Paths
        Snapshot
    end

    subgraph processing["Parsing And Normalization"]
        Parse
        Normalize
    end
```

### Main Data Flow

1. `getChromeProfiles(const QueryContext&)` starts the operation.
2. `getChromeProfileSnapshotList` obtains candidate profiles from `getChromeProfilePathList`.
3. User rows are obtained through the system user helpers and filtered to rows containing a numeric `uid` and a `directory`.
4. The selected platform determines the browser path suffixes to test.
5. A path is accepted as a profile when it contains a readable `Preferences` or `Secure Preferences` file.
6. The module reads the profile configuration files and enumerates extension directories.
7. Extension paths referenced by either preference file are moved into the referenced collection; all other readable extensions remain unreferenced.
8. `getChromeProfilesFromSnapshotList` parses the snapshot and creates `ChromeProfile` and `ChromeProfile::Extension` objects.
9. Consumers can read the normalized list and map its fields to SQL columns.

## Platform And Browser Discovery

The implementation selects one path map according to the runtime platform. The path suffix is appended to each user directory, canonicalized when possible, and then checked as either a profile itself or as a directory containing profile subdirectories.

| Platform | Supported Browser Types | Representative Profile Roots |
| --- | --- | --- |
| Windows | Chrome, Chrome Beta, Chrome Dev, Chrome Canary, Brave, Chromium, Yandex, Edge, Edge Beta, Opera, Vivaldi | `AppData\\Local\\Google\\Chrome\\User Data`, `AppData\\Local\\Microsoft\\Edge\\User Data` |
| macOS | Chrome, Chrome Beta, Chrome Dev, Chrome Canary, Brave, Chromium, Yandex, Edge, Edge Beta, Opera, Vivaldi, Arc | `Library/Application Support/Google/Chrome`, `Library/Application Support/Arc/User Data` |
| Linux | Chrome, Chrome Beta, Chrome Dev, Brave, Chromium, Yandex, Opera, Vivaldi | `.config/google-chrome`, `.config/BraveSoftware/Brave-Browser`, `.config/chromium` |

The Linux map includes both a conventional Chromium location and a Snap-specific location. Browser names returned by `getChromeBrowserName` are normalized strings such as `chrome`, `chrome_beta`, `brave`, `chromium`, `edge`, and `arc`.

A profile is not accepted merely because its parent browser directory exists. `isValidChromeProfile` requires at least one readable configuration file. This prevents unrelated directories and incomplete installations from entering the result set.

## Snapshot Capture

`ChromeProfileSnapshot` is an intermediate representation designed to minimize repeated filesystem access and JSON parsing. It contains:

- Browser type, absolute profile path, and owning user ID.
- Raw `Preferences` content.
- Raw `Secure Preferences` content.
- A map of referenced extensions.
- A map of unreferenced extensions.

Each snapshot extension stores its absolute directory path and raw `manifest.json` content. The two extension maps preserve an important distinction: an extension can be present on disk without being listed in the profile preferences, while a preference can reference an extension outside the normal profile extension directory.

```mermaid
flowchart TD
    Profile["Candidate Profile"] --> Config["Read Preferences And Secure Preferences"]
    Profile --> ExtensionDir["Enumerate Extensions Directory"]
    ExtensionDir --> Unreferenced["Initially Unreferenced Extensions"]
    Config --> ReferencedPaths["Referenced Extension Paths"]
    ReferencedPaths --> Reclassify["Move Or Read Referenced Extensions"]
    Unreferenced --> Reclassify
    Reclassify --> Snapshot["Chrome Profile Snapshot"]
```

The capture process skips unreadable manifests. Built-in extension paths are recognized so expected unreadable resources do not produce the same warning level as ordinary extension failures. Malformed preference JSON causes the profile snapshot to be discarded because referenced-extension classification cannot be trusted.

## Normalized Profile Model

`ChromeProfile` is the public normalized representation returned to consumers. It contains the browser type, profile path, profile name, user ID, and an extension list.

Each `ChromeProfile::Extension` contains:

- `path`: Absolute extension directory path.
- `referenced`: Whether profile preferences reference the extension.
- `profile_settings`: Selected settings from the preferences object, including `from_webstore`, `state`, `install_time`, and the preference-derived `referenced_identifier`.
- `properties`: Selected manifest properties.
- `manifest_json`: The parsed manifest re-rendered as compact JSON.
- `manifest_hash`: SHA256 hash of the original manifest content.
- `content_scripts_matches`: Pairs of JavaScript files and match patterns.
- `opt_computed_identifier`: Optional identifier computed from the manifest `key`.

The normalized model deliberately keeps both human-readable property values and JSON encodings for array properties. For example, `permissions` and `optional_permissions` are exposed as comma-separated strings and as JSON-valued companion properties.

## Manifest And Profile Parsing

The parser uses Boost Property Tree to read JSON. Parsing is intentionally defensive: missing optional nodes are skipped, while malformed documents return a failure status to the caller.

### Profile Names

`getProfileNameFromPreferences` reads `profile.name`. If the regular preferences do not contain a usable name, the secure preferences are tried. Opera is treated as a special case because its profile name may not be available; other browsers are skipped when no name can be acquired.

### Manifest Properties

The implementation copies the following manifest values when present:

- `name`
- `update_url`
- `version`
- `author`
- `default_locale`
- `current_locale`
- `background.persistent`
- `description`
- `permissions`
- `optional_permissions`
- `key`

String arrays are emitted both as a comma-separated value and as compact JSON. Missing properties do not fail the extension, allowing manifests with different schemas or optional fields to be represented consistently.

### Content Scripts

`getExtensionContentScriptsMatches` walks the manifest `content_scripts` array. For each entry containing both `matches` and `js`, it creates one `ContentScriptsEntry` for every match and JavaScript combination. This produces a flattened list suitable for table rows or serialized output.

### Localization

Manifest values beginning with `__MSG_` are resolved using the extension's `_locales/<locale>/messages.json` file. The locale is selected from `default_locale`, then `current_locale`, and finally defaults to `en`. If localization data cannot be read or parsed, the extension remains available, but the localization failure is logged and the original value is retained.

## Extension Identifier And Time Conversion

`computeExtensionIdentifier` derives the conventional extension identifier from the manifest `key`:

1. Locate the `key` manifest property.
2. Base64-decode it.
3. Compute its SHA256 digest.
4. Use the first 32 hexadecimal characters.
5. Convert each hexadecimal value to a letter beginning at `a`.

The operation returns an `ExpectedExtensionKey`, allowing callers to distinguish missing properties, invalid Base64, hashing failures, and transformation failures. An identifier is optional in the normalized extension because not every manifest supplies a usable key.

`webkitTimeToUnixTimestamp` converts microseconds since the WebKit epoch, 1 January 1601, to Unix seconds by dividing by one million and subtracting `11644473600`. Invalid input and negative results are returned as conversion errors rather than silently producing an invalid timestamp.

```mermaid
flowchart TD
    Key["Manifest Key"] --> Decode["Base64 Decode"]
    Decode --> Digest["SHA256 Digest"]
    Digest --> Prefix["First 32 Hex Characters"]
    Prefix --> Letters["Hex Values To Letters"]
    Letters --> Identifier["Optional Extension Identifier"]
```

## Error Handling And Observability

The module uses `Status` for filesystem and parsing operations and `Expected` for conversions whose error categories are meaningful to callers. Important behaviors include:

- Invalid user IDs are logged and excluded from profile discovery.
- Missing or unreadable profile configuration prevents that profile from being captured.
- Invalid preferences or secure preferences cause the affected profile to be skipped during normalization.
- Unreadable ordinary manifests are logged; known built-in resources are handled more quietly.
- Missing optional manifest properties are tolerated.
- Failed localization does not invalidate the extension.
- Failed identifier computation is logged while leaving the optional identifier empty.

This design favors partial results: a bad extension or profile should not prevent valid profiles and extensions from being returned.

## Component Responsibilities

| Component | Responsibility |
| --- | --- |
| `ChromeProfileSnapshot` | Raw, minimally parsed profile capture and extension classification. |
| `ChromeProfileSnapshot::Extension` | Raw extension path and manifest content. |
| `ChromeProfile` | Normalized browser profile returned to table consumers. |
| `ChromeProfile::Extension` | Normalized extension metadata, settings, hashes, content scripts, and identifiers. |
| `ContentScriptsEntry` | One JavaScript file and URL match-pattern pair. |
| `ChromeProfilePath` | Internal browser-type, path, and user-ID discovery record. |
| `ExtensionProperty` | Internal description of a manifest property to copy and its output name. |
| `UserInformation` | Internal user ID and home-directory pair derived from query-constrained user rows. |
| `getChromeProfiles` | Public orchestration entry point for discovery, capture, parsing, and normalization. |
| `getChromeProfilesFromSnapshotList` | Converts raw snapshots into normalized profiles. |
| `getExtensionFromSnapshot` | Converts one raw extension into normalized metadata. |
| `getExtensionProfileSettings` | Extracts preference-backed extension settings. |
| `getExtensionContentScriptsMatches` | Flattens content-script match and script arrays. |
| `computeExtensionIdentifier` | Derives an optional identifier from a manifest key. |
| `webkitTimeToUnixTimestamp` | Converts WebKit timestamps to Unix timestamps. |

## Dependencies And Integration Boundaries

The module integrates with existing osquery services rather than owning platform abstractions itself:

- Core table types provide `QueryContext`, `Status`, and table-facing data conventions.
- Filesystem utilities provide file reads, directory enumeration, readability checks, and path handling.
- System table utilities provide user rows used to constrain discovery.
- Hashing utilities calculate manifest SHA256 values and extension identifiers.
- Base64 utilities decode extension keys.
- Platform information selects the Windows, macOS, or Linux path map.
- Logging records malformed profiles, unreadable manifests, localization failures, and conversion problems.
- Boost Property Tree parses and re-renders JSON.

The module receives query constraints through `QueryContext`, but the supplied implementation does not define how a consuming SQL table presents those constraints. Consumers should therefore treat `getChromeProfiles` as the boundary between table-specific query handling and shared Chrome discovery.

## Performance And Consistency Characteristics

The snapshot layer exists to avoid repeatedly reading the same profile files when multiple output rows are generated from one profile. Configuration files and manifests are read once per snapshot, then parsed during normalization. Extension enumeration is performed before preference classification so both referenced and unreferenced extensions can be represented.

Results reflect the filesystem state observed during one discovery pass. Profiles or extensions created, removed, or modified while the pass is running may produce partial or mixed observations. The module does not provide transactional filesystem snapshots.

## Security And Privacy Considerations

The module reads browser preferences, secure preferences, extension manifests, profile paths, user IDs, permissions, content-script match patterns, and installation metadata. These values can reveal user activity, installed software, and browser configuration. Consumers should apply appropriate access controls and avoid exposing raw paths or manifest contents more broadly than necessary.

`Secure Preferences` is read as a configuration source, but this module does not decrypt browser secrets. The extension key is used for identifier derivation; the source key and raw profile configuration are not transformed into credentials by this code.

## Maintenance Guidance

When adding a browser variant, update the platform-specific path map, the browser-name map, and any associated tests or table documentation. When adding a manifest field, update the property descriptor list and decide whether the field is scalar or an array. Changes to snapshot classification should preserve the distinction between referenced and unreferenced extensions.

When changing parsing behavior, retain the current partial-result strategy unless the consumer explicitly requires all-or-nothing output. New filesystem reads should also consider canonicalization failures, unreadable files, built-in extension paths, and platform-specific path separators.

For implementation details, consult the verified source files linked in the introduction. No additional module documentation files are generated for this cohesive two-file utility module.
