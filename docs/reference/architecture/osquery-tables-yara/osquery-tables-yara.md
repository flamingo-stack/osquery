# Osquery Tables Yara

## Purpose

The Osquery Tables Yara module connects YARA rule scanning to operating-system file-change events. It watches configured files or paths, selects rule groups by configuration category, scans changed files with YARA, and emits only events that produce one or more rule matches.

The module contains two platform implementations:

- The POSIX implementation in `osquery/tables/yara/yara_events.cpp` uses macOS FSEvents or Linux inotify.
- The Windows implementation in `osquery/tables/yara/windows/yara_events.cpp` uses the NTFS event publisher.

Both implementations register an event subscriber named `yara_events`. They share the YARA configuration parser, compiled rule collection, callback result fields, and fast-mode file scanning behavior.

## Architecture Overview

```mermaid
flowchart TD
    Config["YARA and file_paths configuration"] --> Subscriber["YARA event subscriber"]
    Subscriber --> Publisher["Platform file-event publisher"]
    Publisher --> Callback["YARA event callback"]
    Callback --> Category["Resolve category and rule groups"]
    Category --> Rules["Compiled YARA rules"]
    Rules --> Scan["Scan changed file"]
    Scan --> Result["Populate match result row"]
    Result --> Output["Emit event row"]
```

The configuration category is the join key between osquery's general `file_paths` configuration and the YARA parser's `file_paths` object. A category identifies both the paths to monitor and the groups of compiled YARA rules to apply.

## Runtime Flow

1. Configuration refresh invokes `configure()` on the registered subscriber.
2. Existing subscriptions are removed so the subscriber reflects the current configuration.
3. The subscriber obtains the special `yara` configuration parser.
4. If the parser or its `file_paths` object is missing, configuration ends without creating subscriptions.
5. Categories are matched against osquery's configured file-path categories.
6. Each platform resolves or subscribes to the paths associated with a matching category.
7. A qualifying file event invokes `Callback()`.
8. The callback creates a result row containing event metadata and empty match fields.
9. The category selects one or more named rule groups from the YARA configuration.
10. Each available compiled rule group scans the target file in YARA fast mode.
11. `YARACallback` updates match-related fields in the row.
12. The row is emitted only when at least one match was recorded.

## Platform Implementations

Detailed implementation notes are available in:

- [Posix Events](osquery-tables-yara/posix_events/posix_events.md)
- [Windows Events](osquery-tables-yara/windows_events/windows_events.md)

### Linux and macOS

The portable implementation aliases its event subscriber to the platform-specific publisher:

- macOS uses `FSEventsEventPublisher` and records the FSEvents transaction identifier.
- Linux uses `INotifyEventPublisher`; its transaction identifier is effectively a no-op.

The subscription mask includes creation, modification, and move-into-directory events. The callback accepts the normalized actions `UPDATED`, `CREATED`, and `MOVED_TO`; other actions return an invalid-action status.

Subscriptions use the configured path directly and are non-recursive. Each subscription stores its category so the callback can select the corresponding YARA rule groups.

### Windows

The Windows implementation derives from the NTFS file-event subscriber. Instead of subscribing to each raw configured path directly, it duplicates the publisher's path matching setup:

- It collects configured file categories from `Config::get().files()`.
- It resolves include and exclude patterns with `resolveFilePattern()`.
- It calls `processConfiguration()` for each YARA category.
- It subscribes with the NTFS publisher's callback routing and filtering behavior.

The callback converts NTFS event types through `kNTFSEventToStringMap`, then records the action and target path. Windows results do not include the POSIX transaction identifier.

## Event Result Model

Each candidate event starts with the following fields:

| Field | Meaning |
| --- | --- |
| `action` | Normalized file creation, update, move, or NTFS action description. |
| `target_path` | File path passed to YARA. |
| `category` | Configuration category that selected the event and rules. |
| `transaction_id` | macOS FSEvents transaction identifier; initialized by the POSIX implementation and not used by Linux inotify. |
| `count` | Number of recorded YARA matches, initially zero. |
| `matches` | Match names or other match data populated by the shared YARA callback. |
| `strings` | Matched string information populated by the shared YARA callback. |
| `tags` | Rule tags populated by the shared YARA callback. |

Rows are intentionally suppressed when scanning succeeds but produces no matches. This keeps the event stream focused on files that matched at least one configured rule.

## Configuration Relationship

The subscriber expects two related configuration views:

- The YARA parser must expose a top-level `file_paths` object. Each property name is a category, and each property value is an array of rule-group names.
- The general osquery file-path configuration must contain the same category names and their paths.

A category present only in the YARA configuration is skipped and logged at verbose level. A rule-group name that is not present in the parser's compiled rule map is also skipped and logged. These conditions do not stop other categories or rule groups from being processed.

```mermaid
flowchart LR
    FileConfig["file_paths category"] --> Paths["Monitored paths"]
    YaraConfig["YARA file_paths category"] --> Groups["Rule-group names"]
    Paths --> Event["File event"]
    Groups --> Scan["YARA scan"]
    Event --> Scan
    Scan --> Match["Match fields"]
```

## Error Handling and Filtering

The implementations use early returns for unavailable configuration:

- Missing YARA parser: no subscriptions during configuration, or an error status during callback processing.
- Missing or malformed YARA `file_paths`: no subscriptions.
- Missing category in the general file-path configuration: category is skipped.
- Invalid platform event action on Linux or macOS: callback returns an invalid-action status.
- Failed dynamic cast to `YARAConfigParserPlugin`: callback returns an error status.
- YARA scan failure: callback returns an error status containing the YARA error code.
- No YARA match: the event is not emitted.

The subscriber removes existing subscriptions before rebuilding them. This prevents stale paths and rule categories from remaining active after a configuration refresh.

## Dependencies and Responsibilities

The module assembles behavior from several osquery subsystems:

- The configuration subsystem supplies the YARA parser, category data, and configured file paths.
- The event subsystem delivers platform-specific file changes and manages subscription contexts.
- The filesystem subsystem resolves Windows include and exclude patterns.
- The YARA integration supplies compiled rules, `yr_rules_scan_file()`, scan flags, and the shared result callback.
- The registry subsystem makes the subscriber discoverable as the `yara_events` event subscriber.
- The logging subsystem reports skipped categories, skipped rule groups, and verbose subscription details.

The module is an event-driven detector rather than a general-purpose table scan. It does not enumerate all files on demand; it reacts to publisher events and scans the event target when the event passes platform-specific filtering.

## Portability Considerations

The source is compiled conditionally by platform:

- Linux and macOS share most control flow but use different event publisher types and event masks.
- Windows uses NTFS-specific subscription configuration and event normalization.
- The YARA rule-selection and scan logic is intentionally consistent across implementations.
- The Windows source aliases NTFS context types to the generic names used by the shared callback structure.

## Observability and Performance

YARA scans use `SCAN_FLAGS_FAST_MODE`, which favors responsive event handling. The module scans only event paths selected by configured categories and only emits rows with matches. Verbose logging can show missing category mappings, missing rule groups, and subscription creation, which is useful when validating configuration without changing result semantics.

## Maintenance Notes

When changing this module, preserve the following invariants:

1. The subscriber remains registered under the `yara_events` name.
2. YARA categories continue to map consistently to both file paths and rule groups.
3. Subscription cleanup occurs before configuration is rebuilt.
4. Candidate rows retain the fields expected by `YARACallback`.
5. Platform-specific event filtering does not bypass the shared category and rule-selection model.
6. Files are emitted only after a successful scan records a match.

The module has no recorded upstream or downstream artifact relationships in the available ecosystem snapshot. That snapshot has partial coverage, so the absence of a listed consumer is not proof that no external consumer exists.
