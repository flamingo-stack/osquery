# Libdevmapper Config

The Libdevmapper Config module defines the configuration model and access API used by the bundled libdevmapper/LVM2 configuration layer. It provides the types and functions needed to represent configuration trees, load files and profiles, merge sources, validate settings, resolve defaults, and write configuration output.

The module is implemented by `libraries/cmake/source/libdevmapper/config/config.h`. The supplied component inventory identifies the public data structures in that header; implementation details such as parsing and file I/O are exposed through the function declarations and are performed by the corresponding libdevmapper configuration implementation.

## Purpose And Scope

Libdevmapper Config sits below osquery features that inspect Linux storage and device state. Its responsibility is configuration management rather than device discovery itself. The API separates several concerns:

- Configuration source ownership, including files, merged files, command-line strings, and command or metadata profiles.
- Configuration tree representation through `dm_config_tree` and `dm_config_node`.
- Configuration definitions, defaults, version metadata, and policy flags through `cfg_def_item_t`.
- Validation and per-setting status tracking through `cft_check_handle`.
- Source precedence and selective merging through `merge_config_tree`.
- Typed lookup of strings, integers, booleans, floats, and arrays.
- Serialization of current, default, differential, and profile-capable configuration views.

This header is a C interface. The module does not define an osquery SQL table, daemon endpoint, or network protocol.

## Architectural Position

The module is part of the vendored `libdevmapper` source tree and is consumed by code that needs LVM-style configuration semantics. The module depends directly on the public `libdevmapper.h` definitions and on the generated configuration setting identifiers included from `config_settings.h`.

```mermaid
flowchart TD
    Callers["LVM And Device-Mapping Callers"] --> Context["cmd_context"]
    Context --> Sources["Configuration Sources"]
    Sources --> Trees["dm_config_tree"]
    Definitions["config_settings.h Definitions"] --> DefTree["Configuration Definition Trees"]
    Trees --> Merge["Merge And Override Operations"]
    DefTree --> Validate["Validation And Default Resolution"]
    Merge --> Lookup["Typed Configuration Lookup"]
    Validate --> Lookup
    Lookup --> Runtime["Effective Runtime Settings"]
```

The module is platform-sensitive through the build that supplies libdevmapper. The module tree lists the configuration component itself once, while other platform-specific libraries in the tree provide surrounding osquery functionality. No Windows-specific Libdevmapper Config component is listed in the supplied inventory.

## Core Data Model

### Configuration Sources

`config_source_t` identifies where a configuration tree came from:

| Source | Meaning |
| --- | --- |
| `CONFIG_UNDEFINED` | Uninitialized or undefined configuration. |
| `CONFIG_FILE` | Configuration loaded from one file. |
| `CONFIG_MERGED_FILES` | Configuration produced by merging multiple files. |
| `CONFIG_STRING` | Configuration supplied as a command-line configuration string. |
| `CONFIG_PROFILE_COMMAND` | Configuration supplied by a command profile. |
| `CONFIG_PROFILE_METADATA` | Configuration supplied by a metadata profile. |
| `CONFIG_FILE_SPECIAL` | Special-purpose configuration, such as metadata or persistent-filter data. |

The source is retained on configuration objects and profiles so callers can distinguish ordinary file configuration from overrides and specialized inputs.

### Configuration Trees And Nodes

`dm_config_tree` is the owning tree abstraction used throughout the API. Individual settings are represented by `dm_config_node`. Callers can obtain a tree from a source, read it, merge it, query it, write it, and finally destroy it with `config_destroy`.

The header also exposes `dm_list`, which is used for intrusive lists such as loaded profiles and pending profiles. `device` and `cmd_context` are forward declarations, allowing this configuration interface to interact with device-backed reads and command-specific runtime defaults without defining those larger subsystems here.

```mermaid
classDiagram
    class dm_config_tree {
        configuration source
        configuration nodes
    }
    class dm_config_node {
        setting name
        setting value
        child nodes
    }
    class profile {
        dm_list list
        config_source_t source
        const char name
        dm_config_tree cft
    }
    class profile_params {
        char dir
        profile global_command_profile
        profile global_metadata_profile
        dm_list profiles_to_load
        dm_list profiles
        profile shell_profile
    }
    class cft_check_handle {
        cmd_context cmd
        dm_config_tree cft
        config_source_t source
        status per setting
    }
    dm_config_tree "1" *-- "many" dm_config_node
    profile --> dm_config_tree : owns or references
    profile_params o-- profile : manages
    cft_check_handle --> dm_config_tree : validates
```

### Profiles

A `profile` associates a name and source type with a configuration tree. `profile_params` maintains the profile directory and the profile lifecycle:

1. Profiles can be registered with `add_profile`.
2. Registered profiles can remain pending in `profiles_to_load`.
3. `load_pending_profiles` loads pending entries.
4. Loaded entries are tracked in `profiles` and are available for lookup.
5. A command profile, metadata profile, or interactive shell profile can be selected for a particular execution context.

Profile customization is controlled by configuration-definition flags. In particular, `CFG_PROFILABLE` permits profile customization, while `CFG_PROFILABLE_METADATA` also permits attachment to volume-group or logical-volume metadata.

## Configuration Definitions

A configuration definition describes what a setting is, how it is typed, which default it has, and which versions or policies apply to it. `cfg_def_item_t` contains:

- An integer identifier and parent identifier for tree placement.
- The configuration name.
- A bitmask of accepted types from `cfg_def_type_t`.
- A static or runtime default in `cfg_def_value_t`.
- Definition flags, including advanced, deprecated, profile-capable, disabled, and validation behavior.
- The version in which the setting appeared.
- An optional preconfigured or unconfigured default.
- Deprecation and explanatory comments.

The available setting identifiers are generated through macro expansion while including `config_settings.h`. This gives the implementation a stable numeric ID for each section and setting while allowing the same definition list to generate related tables.

### Supported Definition Types

`cfg_def_type_t` supports sections and settings of the following kinds:

- `CFG_TYPE_SECTION`
- `CFG_TYPE_ARRAY`
- `CFG_TYPE_BOOL`
- `CFG_TYPE_INT`
- `CFG_TYPE_FLOAT`
- `CFG_TYPE_STRING`

Runtime defaults use function pointers whose signatures receive a `cmd_context` and, where applicable, a `profile`. Static defaults are stored in the same union as runtime function pointers, allowing lookup code to use one definition representation.

### Definition Flags

The definition flags control output, customization, validation, and compatibility behavior. Important examples include:

- `CFG_NAME_VARIABLE`: the setting name is variable.
- `CFG_ALLOW_EMPTY`: empty values are valid.
- `CFG_ADVANCED` and `CFG_UNSUPPORTED`: classify settings for filtered output or checks.
- `CFG_PROFILABLE` and `CFG_PROFILABLE_METADATA`: permit profile-based customization.
- `CFG_DEFAULT_UNDEFINED`, `CFG_DEFAULT_COMMENTED`, and `CFG_DEFAULT_RUN_TIME`: describe default presentation and evaluation.
- `CFG_DISABLED`: forces use of defaults because the setting is disabled.
- `CFG_FORMAT_INT_OCTAL`: formats integer output in octal form.
- `CFG_SECTION_NO_CHECK`: disables checks for a complete subtree.
- `CFG_DISALLOW_INTERACTIVE`: prevents interactive command overrides.

Each tree instance can additionally mark settings with `CFG_USED`, `CFG_VALID`, and `CFG_DIFF` during validation and comparison.

## Definition Tree Views

`cfg_def_tree_t` determines which logical view `config_def_create_tree` produces. The views include:

- Current explicitly configured values.
- Missing values that resolve through defaults.
- The full effective tree.
- All default settings.
- Settings introduced in a target version or since a target version.
- Profile-capable settings, including command-profile and metadata-profile subsets.
- Settings that differ from defaults.
- A complete list of nodes.

`config_def_tree_spec` supplies the command context, current tree, requested view, target version, and output filters. It can omit advanced, unsupported, deprecated, or local settings and can request summaries, comments, version annotations, additional spacing, or unconfigured paths.

```mermaid
flowchart LR
    Current["Current Configuration"] --> Spec["config_def_tree_spec"]
    Defaults["Definition Defaults"] --> Spec
    Version["Target Version"] --> Spec
    Spec --> View{{"Requested Tree View"}}
    View --> Effective["Full Effective Tree"]
    View --> Missing["Missing Settings"]
    View --> Diff["Differences From Defaults"]
    View --> Profiles["Profile-Capable Settings"]
    View --> Output["config_write Output"]
```

## Configuration Lifecycle

A typical file-backed configuration lifecycle is:

1. Open a source with `config_open`, or use `config_file_open_and_read` for a combined open-and-read operation.
2. Read the file with `config_file_read` or read selected device-backed ranges with `config_file_read_fd`.
3. Inspect timestamps and file metadata with `config_file_timestamp`, `config_file_changed`, and `config_file_check`.
4. Merge additional configuration with `merge_config_tree` when more than one source participates.
5. Apply an explicit string or profile override when required.
6. Validate the resulting tree with `config_def_check` or `config_force_check`.
7. Resolve effective values using the typed `find_config_tree_*` functions.
8. Write a definition or effective view with `config_write` when configuration output is requested.
9. Release the tree with `config_destroy`.

```mermaid
sequenceDiagram
    participant Caller
    participant Config as Libdevmapper Config
    participant Source as File Or Device
    participant Validator
    Caller->>Config: config_open(source, filename, keep_open)
    Config->>Source: Read configuration data
    Source-->>Config: Parsed dm_config_tree
    Caller->>Config: merge_config_tree(...)
    Caller->>Validator: config_def_check(handle)
    Validator-->>Caller: Validation status
    Caller->>Config: find_config_tree_* lookup
    Config-->>Caller: Effective typed value
    Caller->>Config: config_destroy(tree)
```

## Loading, Overrides, And Merging

The API supports several ways to obtain the effective tree:

- `get_config_tree_by_source` retrieves a tree associated with a source.
- `remove_config_tree_by_source` removes and returns a source-specific tree.
- `override_config_tree_from_string` installs a command-line configuration override.
- `override_config_tree_from_profile` installs a profile override.
- `get_config_tree_check_handle` obtains a reusable validation handle for a tree.
- `config_get_source_type` reports the source associated with a tree.

`merge_config_tree` accepts either `CONFIG_MERGE_TYPE_RAW` or `CONFIG_MERGE_TYPE_TAGS`. Raw merging replaces old values with new values. Tag-aware merging applies special behavior for tag configurations: it skips the tags section and merges, rather than blindly replacing, selected settings such as `activation/volume_list`, `devices/filter`, and `devices/types`.

```mermaid
flowchart TD
    Base["Base Configuration Tree"] --> Merge["merge_config_tree"]
    Additional["Additional Configuration Tree"] --> Merge
    Mode{{"Merge Mode"}} --> Merge
    Merge --> Raw["Raw Replacement"]
    Merge --> Tags["Tag-Aware Selective Merge"]
    Override["String Or Profile Override"] --> Effective["Effective Configuration"]
    Raw --> Effective
    Tags --> Effective
```

## Validation And Typed Lookup

`cft_check_handle` carries the state for one validation run. It includes the command context, configuration tree, source, flags for forcing or suppressing checks, options to skip previously checked trees, a request to check differences from defaults, filters for advanced or unsupported settings, a set of disallowed flags, and a status byte for every generated configuration item.

Use `config_def_check` when the caller needs a reusable handle and retained status. Use `config_force_check` when the caller needs a one-shot check that creates and discards its internal handle. The result is an integer status; diagnostic message behavior is controlled by the handle flags.

Two lookup families are intentionally distinct:

- `find_config_node` and `find_config_bool` are direct lookups that do not inspect configuration overrides and are documented for the tags section.
- `find_config_tree_node`, `find_config_tree_str`, `find_config_tree_int`, `find_config_tree_int64`, `find_config_tree_float`, `find_config_tree_bool`, and `find_config_tree_array` inspect an override tree first and then resolve the requested value using the active configuration and profile context.

The string API includes both a normal form and `find_config_tree_str_allow_empty`, which preserves valid empty strings when the definition permits them.

## Runtime Defaults

Some defaults depend on the command context, profile, or runtime environment. The header declares runtime default functions for settings such as:

- Device cache and device-cache directory locations.
- Backup and archive directories.
- The configuration profile directory.
- Mirror image fault policy.
- Thin-pool and cache-pool chunk sizes.
- Cache policy and maximum cache-pool chunks.

The `get_default_unconfigured_*` variants provide unconfigured path or value forms. Several unconfigured defaults are explicitly defined as `NULL`, indicating that no separate unconfigured representation is supplied for those settings.

```mermaid
flowchart TD
    Request["Typed Setting Request"] --> Definition["cfg_def_item_t"]
    Definition --> Static["Static Default"]
    Definition --> Runtime["Runtime Default Function"]
    Context["cmd_context"] --> Runtime
    Profile["profile"] --> Runtime
    Static --> Value["Effective Typed Value"]
    Runtime --> Value
    Override["Override Tree"] --> Value
```

## File State And Integrity Support

The file helpers provide more than parsing:

- `config_file_read_fd` can read one or two file ranges and optionally apply a checksum function.
- `config_file_check` reports file information and can return the relevant filename.
- `config_file_timestamp` exposes the timestamp associated with a configuration tree.
- `config_file_changed` detects whether the backing file changed since it was read.
- `keep_open` on `config_open` controls whether the opened source remains available to later operations.

These operations allow callers to detect stale configuration before reusing a tree and to support configuration stored in device-backed regions.

## Writing Configuration

`config_write` serializes a configuration tree according to a `config_def_tree_spec`. Its arguments allow the caller to choose the destination file and pass command-style arguments that influence output. The definition-tree view controls whether the output represents current values, defaults, missing values, differences, or profile-capable settings. Formatting flags in the specification control comments, summaries, version annotations, spacing, and handling of advanced or deprecated entries.

`config_def_get_path` maps a generated setting ID to its configuration path. This is useful for diagnostics, validation reporting, and tools that need to describe a setting without traversing the tree manually.

## Error And Compatibility Considerations

The supplied header exposes integer return values for loading, validation, checking, writing, and override operations. Callers should treat a non-success result as an operation failure and avoid using a partially initialized tree unless the implementation contract for that specific function says otherwise.

Configuration compatibility is represented explicitly through `since_version`, `deprecated_since_version`, version-filtered definition trees, and deprecation comments. Consumers should prefer generated IDs and lookup functions over hard-coded paths when possible, because the definition list controls the accepted type, default, and supported-version metadata.

The `vsn` macro packs a major, minor, and patch level into 16 bits using three bits for the major value, four bits for the minor value, and nine bits for the patch level. The header notes the current representable maximum as version `7.15.511`.

## Component Inventory

The module tree identifies the following core structures from `config.h`:

- Configuration definitions: `cfg_def_item`, `cfg_def_item_t`, and `config_def_tree_spec`.
- Configuration ownership and traversal: `dm_config_tree`, `dm_config_node`, and `dm_list`.
- Profile management: `profile` and `profile_params`.
- Validation: `cft_check_handle`.
- Command and device integration: `cmd_context` and `device`.
- Platform and file metadata types: `stat` and `timespec`.

The implementation also exposes the configuration lifecycle functions described above, including profile loading, tree creation and destruction, file reading and writing, merging, validation, overrides, source lookup, timestamp checks, and typed value resolution.

## Maintenance Guidance

When changing this module, preserve the relationship between the generated configuration IDs, `config_settings.h`, definition-tree construction, validation status indexing, and typed lookup functions. Changes to flags or profile semantics can affect both configuration output and effective runtime values. Changes to runtime default functions should be reviewed together with path handling, command context initialization, and profile precedence.

Because this module is a vendored libdevmapper configuration interface, changes should also be checked against the corresponding LVM2/libdevmapper behavior and the build-generated configuration definitions. The source location in this repository is `libraries/cmake/source/libdevmapper/config/config.h`.
