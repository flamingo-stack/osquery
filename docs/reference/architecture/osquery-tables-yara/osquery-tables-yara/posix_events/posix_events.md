# Posix Events

## Purpose

The Posix Events sub-module implements YARA file monitoring for Linux and macOS. It adapts the platform event publisher to a common subscriber shape, associates each subscription with a configuration category, scans changed files with the category's YARA rule groups, and emits matching rows.

## Platform Adapters

The implementation selects its publisher at compile time:

- macOS uses `FSEventsEventPublisher` and `FSEventsEventContextRef`.
- Linux uses `INotifyEventPublisher` and `INotifyEventContextRef`.

The event mask covers created, modified, and moved-to events. The callback accepts normalized `UPDATED`, `CREATED`, and `MOVED_TO` actions. macOS records the event transaction identifier; Linux provides the field through the shared row shape but does not supply a meaningful transaction value.

## Subscription Configuration

`configure()` removes previous subscriptions, obtains the `yara` parser, and requires a valid YARA `file_paths` object. It then copies the general configured file categories from `Config::get().files()`.

For every YARA category that also exists in the general file configuration, it creates a non-recursive subscription containing:

- The configured path.
- The platform event mask.
- The category used to select rule groups.

Categories missing from the general file configuration are skipped with a verbose log message.

## Callback Processing

`Callback()` rejects unsupported actions, initializes event metadata, and obtains the compiled rule map from `YARAConfigParserPlugin`. It looks up the event category in the YARA `file_paths` object. Each listed rule-group name is resolved against the compiled rule map and scanned with `yr_rules_scan_file()` using `SCAN_FLAGS_FAST_MODE`.

The shared YARA callback updates `count`, `matches`, `strings`, and `tags`. A row is emitted only when the event has an action and its match field is non-empty. Missing rule groups are skipped, while a YARA scan error is returned as a failure status.

## Data Flow

```mermaid
flowchart TD
    FileEvent["FSEvents or inotify event"] --> Filter["Validate event action"]
    Filter --> Context["Read category from subscription"]
    Context --> Groups["Resolve configured rule groups"]
    Groups --> Scan["Scan event path in fast mode"]
    Scan --> Callback["Shared YARA result callback"]
    Callback --> Emit["Emit only matching row"]
```

## Operational Notes

The implementation is reactive and does not perform an independent directory walk. Subscription paths and rule groups must therefore be configured before relevant events arrive. Configuration refreshes rebuild all subscriptions, preventing old categories and paths from remaining active.
