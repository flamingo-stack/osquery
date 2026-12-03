# Windows Events

## Purpose

The Windows Events sub-module integrates YARA scanning with osquery's NTFS event publisher. It monitors configured include and exclude patterns, translates NTFS events into YARA result rows, selects rule groups by category, and emits rows for matching files.

## Subscription Configuration

`configure()` removes existing subscriptions and requires the YARA parser to expose a `file_paths` object. It obtains the general file category map from `Config::get().files()` and iterates over YARA categories.

For each category present in both configurations, the implementation:

1. Resolves configured include patterns with `resolveFilePattern()`.
2. Resolves category-specific exclude patterns from the general `file_paths` document.
3. Creates an NTFS subscription context.
4. Stores the category in the context.
5. Passes include and exclude paths to `processConfiguration()`.
6. Registers the callback with the NTFS event subscriber.

This duplication of path configuration is deliberate. The NTFS publisher uses the include and exclude sets when deciding whether to route an event to the callback.

## Callback Processing

The callback iterates over NTFS events and discards events rejected by `shouldEmit()`. For each remaining event, it maps the NTFS event type through `kNTFSEventToStringMap`, records the target path and category, and initializes the YARA result fields.

The category selects an array of rule-group names from the YARA configuration. Each group is resolved through `YARAConfigParserPlugin::rules()`. Available groups scan the event path with `yr_rules_scan_file()` and `SCAN_FLAGS_FAST_MODE`. Missing groups are logged and skipped.

The row is added to the event batch only when the shared YARA callback records a match. The batch API allows multiple matching NTFS events to be delivered together.

## Data Flow

```mermaid
flowchart TD
    Config["YARA and file_paths configuration"] --> Resolve["Resolve include and exclude patterns"]
    Resolve --> NTFS["NTFS event publisher"]
    NTFS --> Filter["Apply shouldEmit filter"]
    Filter --> Category["Select category rule groups"]
    Category --> Scan["Scan target path"]
    Scan --> Batch["Add matching rows to batch"]
```

## Error Handling

A missing parser or failed cast to `YARAConfigParserPlugin` returns an error status. A missing category mapping prevents a subscription from being created. A missing rule group does not fail the entire event; it is skipped so other configured groups can run. A non-success YARA result stops processing and returns an error containing the YARA error code.

## Windows-Specific Considerations

The subscriber uses NTFS contexts rather than the POSIX FSEvents or inotify contexts. The callback therefore records action text through the NTFS event map and does not populate a POSIX transaction identifier. File pattern resolution also means that paths are interpreted through the NTFS publisher's matching behavior instead of being treated as direct non-recursive subscriptions.
