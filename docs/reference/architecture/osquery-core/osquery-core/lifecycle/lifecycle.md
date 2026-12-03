# Lifecycle and Configuration

The Lifecycle and Configuration sub-module owns process startup, role selection, flags, platform setup, shutdown coordination, and host identity.

## Core Components

- `FlagDetail` and `FlagInfo` describe flag policy and presentation metadata.
- `AlarmRunnable` bounds graceful shutdown and forces termination after `alarm_timeout`.
- `ShutdownData` coordinates idempotent shutdown requests between threads.
- `PrivateData` stores optional initializer-owned pidfile state.
- `stat` and `tm` provide platform-facing system types used by the portability layer.

## Startup

`Initializer` parses flags, determines whether the process is a daemon, shell, worker, watcher, extension, or test, initializes registries, opens or upgrades the database when needed, activates configuration and logger plugins, attaches events, and starts platform services. Daemon and shell setup intentionally apply different defaults.

## Shutdown

Shutdown requests wake `waitForShutdown` and `waitTimeoutOrShutdown` callers. The main thread stops dispatcher services, joins them, ends event loops, closes database state, cancels the alarm thread, and tears down platform libraries. Calls from non-main service threads to the full shutdown method are rejected.

## Identity and Platform Behavior

Host identity may be based on hostname, hardware UUID, persistent instance UUID, ephemeral UUID, or a specified value. Known placeholder hardware UUIDs are rejected. Platform helpers cover thread naming, COM setup, privilege transitions on POSIX, and platform matching.

## Related Source

See [Osquery Core sources](https://github.com/flamingo-stack/osquery/tree/main/osquery/core) for `flags.h`, `init.cpp`, `shutdown.cpp`, `system.h`, and `system.cpp`.
