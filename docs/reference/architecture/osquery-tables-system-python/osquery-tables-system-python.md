# Osquery Tables System Python

The Osquery Tables System Python module implements the `python_packages` system table. It discovers Python installation and user package directories across supported operating systems, reads package metadata from `.dist-info` and `.egg-info` directories, and exposes the results as osquery rows.

The module is a platform-aware table implementation rather than a Python runtime integration. It does not import Python modules or execute package code. Instead, it searches known filesystem locations and, on Windows, Python installation paths registered in the Windows Registry.

## Purpose and Scope

The Osquery Tables System Python module answers questions such as:

- Which Python packages are installed in standard system site-package directories?
- Which packages are installed for local users?
- Which Python version-specific installation paths are present?
- What package name, version, summary, author, and license metadata is available?
- Where is each package installed, and which user owns the discovered package directory?

The implementation is centered on the `genPythonPackages` table generator and its internal helpers. The only explicitly modeled component in the module tree is `UserPath`, a small tagged value type used while collecting user-specific package search paths.

## Architecture Overview

The module sits between the osquery table framework and platform-specific filesystem or Registry discovery. Query constraints enter through `QueryContext`, package directories are resolved, metadata is parsed, and rows are returned as `QueryData`.

```mermaid
flowchart TD
    Query["SQL query for python_packages"] --> Generator["genPythonPackages"]
    Generator --> Namespace["Namespace handling"]
    Namespace --> Implementation["genPythonPackagesImpl"]
    Implementation --> SystemPaths["System site-package paths"]
    Implementation --> UserPaths["User path discovery"]
    Implementation --> PlatformPaths["Platform-specific paths"]
    SystemPaths --> DirectoryScan["Directory scanning"]
    UserPaths --> DirectoryScan
    PlatformPaths --> DirectoryScan
    DirectoryScan --> Metadata["METADATA or PKG-INFO"]
    Metadata --> Rows["QueryData rows"]
```

### Module Boundary

The module depends on the following osquery subsystems represented in the supplied source:

- **Table framework:** `QueryContext`, `QueryData`, `Row`, namespace handling, constraints, and user enumeration.
- **Filesystem utilities:** directory listing, directory checks, file-pattern expansion, file reads, and symbolic-link inspection.
- **Platform detection:** runtime checks for Windows and macOS behavior.
- **Windows Registry support:** Python installation discovery under `PythonCore` when compiled for Windows.
- **Logging:** warnings for unreadable metadata and errors for invalid user identifiers.
- **Conversion utilities:** splitting metadata lines and converting user IDs to signed 64-bit integers.

The implementation uses Boost filesystem and string utilities for path and suffix handling. No external module links are included here because no verified documentation files for sibling modules were supplied.

## Component Model

### `UserPath`

`UserPath` is the module's core declared component:

- `type` identifies whether the stored value is an integer or a string.
- `intValue` stores a user ID when the value represents ownership.
- `stringValue` stores a discovered filesystem path.
- The integer constructor creates an `Int64` value.
- The string constructor creates a `String` value and moves the supplied string into the object.

The generator stores user path records as maps containing a `user_id` `UserPath` and a `path` `UserPath`. This allows the path-discovery stage to retain both the package search location and the owning user before rows are generated.

```mermaid
classDiagram
    class UserPath {
        +Type type
        +int64 intValue
        +string stringValue
        +UserPath(int64 value)
        +UserPath(string value)
    }

    class UserPathRecord {
        +UserPath user_id
        +UserPath path
    }

    UserPathRecord o-- UserPath
```

## Discovery Sources

### System Site-Packages

When the query does not constrain `directory`, the implementation expands these known patterns:

- `/usr/local/lib/python%/dist-packages`
- `/usr/local/lib/python%/site-packages`
- `/usr/local/lib64/python%/site-packages`
- `/opt/homebrew/lib/python%/dist-packages`
- `/opt/homebrew/lib/python%/site-packages`
- `/usr/lib/python%/dist-packages`
- `/usr/lib/python%/site-packages`
- `/Library/Python/%/site-packages`

The percent character is used as a file-pattern wildcard by `resolveFilePattern`. Each matching site directory is scanned for package metadata directories.

### User Installation Paths

For each user returned by `usersFromContext`, non-Windows systems search relative to the user's home directory using:

- `.pyenv/versions`
- `.local/lib/python%`

On macOS, the additional relative path `Library/Python` is searched.

The implementation first attempts versioned layouts beneath these directories. For example, a pyenv installation may contain a version directory followed by `lib/python%/site-packages`. If no versioned result is found, the implementation falls back to a non-versioned pattern such as `lib/python%`.

Users without either a `uid` or `directory` field are skipped. User IDs are parsed as base-10 64-bit integers. Invalid IDs are logged and excluded from discovery.

### macOS System Frameworks

On macOS, the module additionally searches these framework roots:

- `/System/Library/Frameworks/Python.framework/Versions`
- `/Library/Developer/CommandLineTools/Library/Frameworks/Python3.framework/Versions`

Each version directory is traversed for Python site-package locations. Symbolic-link version entries are ignored during traversal.

### Windows Registry Installations

On Windows, Python installation paths are discovered through Registry key patterns:

- Per-user: `HKEY_USERS\\<user UUID>\\SOFTWARE\\Python\\PythonCore\\%\\InstallPath`
- System-wide: `HKEY_LOCAL_MACHINE\\SOFTWARE\\Python\\PythonCore\\%\\InstallPath`

Only the Registry default value, represented by the name `(Default)`, is used as an installation path. User discovery deliberately requests all users on Windows to preserve existing behavior, so Windows results can include packages for every user rather than only the user associated with the query context.

## Package Metadata Processing

`genSiteDirectories` lists immediate subdirectories under a site-package directory. It processes only directories with one of these suffixes:

- `.dist-info`, using the contained `METADATA` file
- `.egg-info`, using the contained `PKG-INFO` file

Other directories are ignored. The metadata reader splits the file into lines and then splits each line on `:`. Only lines that produce exactly two fields are considered. Recognized fields are:

- `Name`, mapped to `name`
- `Version`, mapped to `version`
- `Summary`, mapped to `summary`
- `Author`, mapped to `author`
- `License`, mapped to `license`

Parsing stops after the `License` field is encountered. If the metadata file cannot be read, a warning is logged and no row is emitted for that package directory.

This parser is intentionally lightweight. It does not implement a complete Python metadata grammar, continuation-line handling, or rich header parsing. Metadata lines that split into more than two colon-delimited fields are ignored.

## Query Execution Flow

The table generator has two entry points:

1. `genPythonPackages` checks for a namespace constraint.
2. It either runs `genPythonPackagesImpl` directly with a `GLOGLogger`, or runs it through `generateInNamespace` for the requested namespace.

Within `genPythonPackagesImpl`:

1. A `directory =` equality constraint is detected.
2. If present, only the constrained directories are scanned.
3. Otherwise, standard system paths are expanded and scanned.
4. If a directory constraint was supplied, results are returned immediately.
5. Without that constraint, user paths are discovered and scanned.
6. macOS framework paths or Windows system Registry paths are added according to the runtime platform.
7. The accumulated `QueryData` is returned.

```mermaid
flowchart TD
    Start["Start table generation"] --> Constraint{{"directory equality constraint?"}}
    Constraint -->|"Yes"| Explicit["Use constrained directories"]
    Constraint -->|"No"| Defaults["Expand default system paths"]
    Explicit --> Scan["Scan site-package directories"]
    Defaults --> Scan
    Scan --> Early{{"Constraint supplied?"}}
    Early -->|"Yes"| Return["Return QueryData"]
    Early -->|"No"| Users["Discover user package paths"]
    Users --> UserScan["Scan user site-package directories"]
    UserScan --> Platform{{"macOS or Windows additions?"}}
    Platform -->|"macOS"| Mac["Scan Python framework versions"]
    Platform -->|"Windows"| Win["Scan machine Registry installations"]
    Platform -->|"Neither"| Return
    Mac --> Return
    Win --> Return
```

## Row Construction

For every accepted package metadata directory, `genSiteDirectories` creates a row with metadata fields when present and adds location and ownership fields:

| Column | Source | Meaning |
| --- | --- | --- |
| `name` | `Name` metadata field | Package name. |
| `version` | `Version` metadata field | Installed package version. |
| `summary` | `Summary` metadata field | Package summary. |
| `author` | `Author` metadata field | Package author. |
| `license` | `License` metadata field | Package license. |
| `directory` | Site-package scan root | Directory containing the package installation. |
| `path` | Matching `.dist-info` or `.egg-info` directory | Package metadata directory. |
| `pid_with_namespace` | Constant value `0` | Process identifier field set to zero because discovery is not process-owned. |
| `uid` | Discovered user ID | User owning the package path, or zero for system paths. |

Missing metadata fields remain absent from the row rather than being synthesized. System and framework packages use `uid = 0`; user package paths use the parsed user ID.

## Data Flow by Installation Type

```mermaid
flowchart LR
    User["User or system account"] --> Root["Installation root"]
    Root --> Version["Optional Python version directory"]
    Version --> Site["site-packages or dist-packages"]
    Site --> Info[".dist-info or .egg-info"]
    Info --> File["METADATA or PKG-INFO"]
    File --> Parse["Recognized metadata fields"]
    Parse --> Row["python_packages row"]
```

The path is retained at two levels: `directory` identifies the site-package root, while `path` identifies the package's metadata directory. This makes it possible to filter by installation root and to distinguish multiple packages within the same Python environment.

## Constraint Behavior

The `directory` constraint has special handling:

- Only equality constraints are used for path selection.
- All equality values are collected into a set, removing duplicates.
- The supplied values are scanned directly rather than expanded from the module's default path list.
- Results are returned immediately after those directories are scanned.
- User, macOS framework, and Windows machine-wide discovery are skipped in this mode.

Other constraints are not used by the path-selection logic shown in this module and are left to the broader table execution behavior.

## Platform Behavior Matrix

| Platform | System paths | User paths | Additional discovery | User scope |
| --- | --- | --- | --- | --- |
| Linux and other non-Windows POSIX platforms | Standard `/usr`, `/usr/local`, and Homebrew patterns | `.pyenv/versions` and `.local/lib/python%` | None beyond shared paths | Users returned by query context |
| macOS | Shared paths plus macOS-compatible patterns | POSIX paths plus `Library/Python` | Python framework version roots | Users returned by query context |
| Windows | Registry-discovered machine installations | Registry-discovered per-user installations | `PythonCore` Registry keys | All users are requested to preserve existing behavior |

The source uses compile-time Windows guards for Registry operations and runtime platform checks for selecting discovery branches.

## Logging and Failure Handling

The module generally treats discovery failures as non-fatal:

- Failure to list a directory causes that search branch to return no paths.
- A path that is not a directory is skipped.
- Unreadable metadata produces a warning and suppresses that package row.
- Invalid user IDs produce an error log and suppress that user's path records.
- Registry glob expansion failures produce an empty Windows path list.
- Symbolic links encountered as Python version directories are skipped.

This behavior allows a query to return partial inventory when permissions, stale paths, or platform-specific resources are unavailable.

## Performance and Filtering Considerations

The table performs filesystem enumeration for each query unless a caller supplies an equality filter on `directory`. Queries that target a known site-package directory avoid the default path scan and also avoid user and platform-specific supplemental scans.

The implementation deduplicates default system paths and constrained paths with `std::set`, but package rows are generated from every discovered package directory. It does not cache metadata or installation paths in the shown code. The amount of work therefore grows with the number of users, Python installations, site-package directories, and package metadata directories visible to the osquery process.

## Operational and Security Notes

- Package metadata is read from the host filesystem and should be treated as host-provided data.
- The table does not verify package signatures, hashes, or installation integrity.
- Discovery may be affected by filesystem permissions and the identity under which osquery runs.
- Windows Registry paths are taken from installation metadata and are subsequently scanned as filesystem paths.
- Because Windows intentionally enumerates all users, results can include packages outside the interactive user's profile.
- Metadata values are not normalized beyond the simple field parser, so consumers should expect missing or incomplete fields for nonstandard metadata files.

## Maintenance Guide

Changes to this module should preserve the separation between discovery and row generation:

1. Add or adjust platform path patterns in the relevant constant set.
2. Keep user ownership attached to discovered paths through `UserPath` records.
3. Use `genSiteDirectories` for consistent package-directory filtering and row construction.
4. Preserve the early return for explicit `directory` equality filtering unless the query contract is intentionally changed.
5. Maintain platform guards around Windows Registry APIs.
6. Update metadata parsing carefully because package metadata can contain optional or formatted fields.
7. Validate behavior on each affected platform, especially macOS framework layouts and Windows per-user Registry hives.

## Summary

The Osquery Tables System Python module provides filesystem- and Registry-based inventory of installed Python packages. Its central flow is: discover candidate site-package directories, identify package metadata directories, parse a small set of metadata fields, and emit rows annotated with installation location and user ownership. `UserPath` carries the typed path and user information needed to bridge user enumeration with row generation, while platform-specific branches extend discovery for macOS frameworks and Windows Registry installations.
