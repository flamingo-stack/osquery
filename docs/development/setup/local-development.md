## Overview

This document explains how to clone, build, run, and debug **osquery** on your workstation. Osquery is a C++ (with Python and bash tooling) project that exposes operating-system state as relational tables queried through an embedded SQLite engine. It ships two primary executables built from a shared main entry point: an interactive shell (devtools) and a background daemon, plus an extension SDK for out-of-process tables. There is no `package.json` or `pom.xml` in this repository — the build is driven by CMake, and this guide reflects that CMake/C++ reality rather than a JavaScript or JVM workflow.

This repository (`flamingo-stack/osquery`) currently publishes no artifact consumed by another repository in the graph, and no repository is recorded as depending on it (coverage is `partial`, so this is not proof that nothing downstream consumes it — see the ecosystem graph below).

```mermaid
flowchart LR
  osquery["osquery (flamingo-stack/osquery)"]
```

> **Note:** The ecosystem snapshot above is generated from the repository graph and may be incomplete for consumers outside this organization's indexed set.

For background on the project and platform this repository belongs to, see ../../getting-started/introduction.md. For hardware and tooling you need before starting, see ../../getting-started/prerequisites.md. For the fastest path to a running build, see ../../getting-started/quick-start.md, and for what to do immediately after your first successful build, see ../../getting-started/first-steps.md.

---

## Clone And Setup

### 1. Clone The Repository

```bash
git clone https://github.com/flamingo-stack/osquery.git
cd osquery
```

### 2. Hardware Requirements

Building osquery compiles a large C++ tree together with a sizeable set of vendored third-party libraries (RocksDB, Thrift, AWS SDK for C++, libarchive, sleuthkit, gflags, glog, and more — see the dependency headers under `libraries/cmake/source/`). Plan for:

| Resource | Minimum | Recommended |
| --- | --- | --- |
| RAM | 24GB | 32GB |
| CPU cores | 6 | 12 |
| Disk | 50GB | 100GB |

Insufficient RAM is the most common cause of out-of-memory failures during parallel linking of the daemon and shell binaries.

### 3. Repository Layout Relevant To Local Development

| Path | Purpose |
| --- | --- |
| `osquery/main/main.cpp`, `osquery/main/main.h` | Shared entry point (`startOsquery`) used by both the daemon and the interactive shell. |
| `osquery/devtools/shell.cpp`, `osquery/devtools/devtools.h` | Interactive SQL shell implementation (osqueryi-equivalent). |
| `osquery/devtools/printer.cpp` | Pretty/JSON/CSV result rendering used by the shell. |
| `osquery/core/` | Core services: flags, registry, watcher, plugin, SQL execution. |
| `osquery/database/` | Database abstraction (`DatabasePlugin`) and the `ephemeral` in-memory backend used for tests and `--disable_database`. |
| `osquery/config/` | Configuration and query-pack loading. |
| `libraries/cmake/source/` | Vendored and generated third-party library sources and per-platform configuration headers. |
| `external/examples/` | Minimal extension SDK examples (`config_plugin`, `read_only_table`, `writable_table`, `string_batch`). |
| `tools/ci/` | CI helper scripts, including the Docker-based toolchain `Makefile` and the copyright-header checker. |
| `openframe/` | OpenFrame-specific integration code (authorization, encryption, token handling). |

A deeper architectural tour of these modules lives under the reference architecture documents, for example ../../reference/architecture/osquery-core/osquery-core.md, ../../reference/architecture/osquery-database/osquery-database.md, and ../../reference/architecture/osquery-devtools/osquery-devtools.md.

### 4. Building

The project builds through CMake, which configures platform-specific toolchains and pulls in the vendored libraries under `libraries/cmake/source/`. Per-platform and per-architecture generated configuration headers already exist in the tree for Linux (`aarch64`/`x86_64`), macOS (`aarch64`/`x86_64`), and Windows, which is why you will see parallel directories such as `libraries/cmake/source/libgcrypt/config/aarch64/config.h` and `libraries/cmake/source/libgcrypt/config/x86_64/config.h`.

Consult ../../getting-started/prerequisites.md for the exact toolchain versions expected on your platform, and ../../getting-started/quick-start.md for the shortest path from a clean clone to a first successful build. This document assumes a working CMake build has already been produced and focuses on how to **run, iterate on, and debug** the resulting binaries.

### 5. Docker-Based Build Container

For a reproducible build environment instead of building directly on the host, `tools/ci/Makefile` defines targets that build the `osquery/builder` Docker image using `buildx`:

```bash
cd tools/ci
make arm    # build and --load a local arm64 image tagged osquerybuilder:arm
make x86    # build and --load a local amd64 image tagged osquerybuilder:x86
```

> The `container` and `push` targets in the same Makefile build and push a multi-platform (`linux/amd64,linux/arm64`) image to a remote registry and are intended for CI, not local iteration — `docker buildx` cannot `--load` a multi-platform build into your local Docker daemon. Use `arm` or `x86` locally depending on your workstation architecture.

Both targets use the `osquery-ubuntu20.04-toolchain.dockerfile` in the same directory as the build definition.

---

## Running Locally

Osquery ships a single compiled entry point, `startOsquery` (declared in `osquery/main/main.h`, implemented in `osquery/main/main.cpp`), that dispatches to one of three modes depending on how the binary is invoked and which flags are set:

```mermaid
flowchart TD
    Start["startOsquery(argc, argv)"] --> Init["osquery::Initializer runner(...)"]
    Init --> Service{"--install or --uninstall?"}
    Service -->|"--install"| InstallSvc["installService() (Windows service)"]
    Service -->|"--uninstall"| UninstallSvc["uninstallService()"]
    Service -->|"neither"| Daemon["runner.initDaemon()"]
    Daemon --> Watcher["runner.initWorkerWatcher(kWatcherWorkerName)"]
    Watcher --> IsWatcher{"isWatcher()?"}
    IsWatcher -->|"yes"| WatcherWait["Watcher process waits/restarts worker"]
    IsWatcher -->|"no"| Mode{"isDaemon()?"}
    Mode -->|"yes"| StartDaemon["startDaemon(runner): scheduler + distributed query service"]
    Mode -->|"no"| StartShell["startShell(runner, argc, argv): interactive SQL shell"]
```

### Shell Mode (Interactive Queries)

When the binary is run interactively (connected to a TTY) with no query-forcing flags, `startShell` in `osquery/main/main.cpp` hands control to `osquery::launchIntoShell` (declared in `osquery/devtools/devtools.h`, implemented in `osquery/devtools/shell.cpp`). This gives you a SQLite-compatible, osquery-aware prompt over the virtual tables:

```bash
# from a local build output directory containing the shell binary
./osqueryi
```

Inside the shell you can run ordinary SQL against osquery's virtual tables, and use dot-commands such as `.tables`, `.schema`, `.mode`, `.show`, and `.connect` to inspect schema and switch output formats. The full command processing loop, SQL execution path (local vs. extension-socket), and output-formatting modes are documented in ../../reference/architecture/osquery-devtools/osquery-devtools.md.

A few flags particularly useful for local development, visible in `osquery/main/main.cpp` and `osquery/devtools/devtools.h`:

| Flag | Effect |
| --- | --- |
| `--pack <name>` | Runs every scheduled query in the named configuration pack immediately and exits (`runPack`), useful for exercising a pack without scheduling. |
| `-A <table>` / `-L` | Select-all from one table, or list all tables, then exit — quick smoke tests of a table implementation. |
| `--connect <path>` | Points the shell at a running extension's Thrift socket instead of the local in-process database (see "Extensions" below). |
| `--disable_events` | Shell sets this automatically when a query is supplied non-interactively, to keep ad hoc runs fast. |

### Daemon Mode

When the compiled binary detects it should run as a background service (`isDaemon()`), `startDaemon` is invoked instead: it starts the `Initializer`, conditionally starts the distributed query service (`startDistributed`), then enters the scheduler run loop (`startScheduler`) and blocks on `runner.waitForShutdown()`. This is the long-running mode used in production and in any workflow that exercises the schedule, distributed queries, or logger plugins end-to-end rather than one-off queries.

### Watcher/Worker Split

`runner.initWorkerWatcher(kWatcherWorkerName)` establishes osquery's watchdog model: a parent **watcher** process can fork/exec a **worker** process (and the watcher may also start optionally loaded extensions). Only worker processes proceed to start the daemon or shell logic — `if (!runner.isWatcher())` gates this in `startOsquery`. When developing against watcher behavior (crash recovery, resource-limit enforcement), remember that the process you attach a debugger to must be the worker, not the watcher, or your breakpoints in table/query code will never be hit.

### Profiling Mode

Passing `--profile <N>` runs the given query `N` times in a tight loop against an `ephemeral` (in-memory) database (`RegistryFactory::get().setActive("database", "ephemeral")`) instead of persistent storage, reporting status codes rather than rows. `--profile_delay <seconds>` sleeps before and after the loop. This is implemented in the `profile()` function in `osquery/main/main.cpp` and is the quickest way to locally measure a query's raw execution cost without daemon or scheduler overhead.

```bash
echo "select * from processes;" | ./osqueryi --profile 50 --profile_delay 1
```

### Running Extensions Locally

The `external/examples/` directory contains minimal, runnable extension examples that link against the SDK headers (`osquery/sdk/sdk.h`):

- `external/examples/config_plugin/main.cpp` — registers a `ConfigPlugin` named `example` via `REGISTER_EXTERNAL`.
- `external/examples/read_only_table/main.cpp` — registers a read-only `TablePlugin` named `example`.
- `external/examples/writable_table/main.cpp` — a fuller `TablePlugin` implementing `insert`, `update`, and `delete_` callbacks over an in-memory map, useful as a template for a new writable table.
- `external/examples/string_batch/main.cpp` — demonstrates batching log lines through `Registry::call("logger", "filesystem", ...)`.

Each example calls `osquery::Initializer` with `ToolType::EXTENSION`, then `startExtension(name, version)`, then blocks on `runner.waitForShutdown()`. Run a built extension binary and point a shell or daemon at its socket with `--connect <path>` (shell) or by loading it as a managed extension, to exercise custom tables or plugins without modifying core osquery code.

### Database Backends While Developing

The core database abstraction (`osquery/database/database.cpp`, documented in ../../reference/architecture/osquery-database/database_core_overview.md) selects between the persistent `rocksdb` plugin and the `ephemeral` in-memory plugin (`osquery/database/ephemeral.cpp`, documented in ../../reference/architecture/osquery-database/ephemeral_storage_overview.md) at initialization. Two flags control this locally:

| Flag | Effect |
| --- | --- |
| `--database_path <path>` (alias `--db_path`) | Selects the on-disk RocksDB location. |
| `--disable_database` | Forces the in-memory `ephemeral` plugin — no state survives process restart, useful for a clean slate on every run. |
| `--database_dump` | Prints the contents of every known storage domain for inspection. |

Using `--disable_database` while iterating on table or config code avoids stale on-disk state from a previous run leaking into your next test.

---

## Hot Reload / Watch Mode

Osquery is a compiled C++ daemon and shell: there is no live hot-module-reload mechanism analogous to a JavaScript dev server, because none of the source material in this repository defines a file-watching build/reload pipeline (no `package.json`, no bundler config, no watch script was found). The realistic "fast iteration" loop for this codebase is:

1. **Rebuild incrementally.** Reconfigure CMake once, then re-invoke your build system; only the translation units you changed (and anything that includes their headers) are recompiled.
2. **Re-run against the ephemeral database** with `--disable_database` so each run starts from a clean state rather than carrying over a previous RocksDB directory.
3. **Prefer the shell over the daemon while iterating on tables or SQL behavior.** `./osqueryi` with a positional query argument or piped SQL (`echo "select ..." | ./osqueryi`) gives you output in one shot, which is faster to iterate against than restarting the full daemon/scheduler loop.
4. **Use `--pack <name>` to re-exercise a scheduled query pack** immediately after a config or query change, instead of waiting for the scheduler's normal interval.
5. **Use `-A <table>` or a direct `select * from <table>;`** to smoke-test a single table you are editing without re-running the whole shell session interactively.

Where a watch-and-restart loop is genuinely useful (for example, repeatedly rebuilding and re-running the shell on every save), wrap the steps above in your own editor or shell-level file watcher — this repository does not define or ship one.

> **Copyright header check:** `tools/ci/scripts/check_copyright_headers.py` walks the tree looking for the canonical osquery copyright block in every `.c`/`.h`/`.cpp`/`.m`/`.mm` file (excluding `libraries/` and generated Thrift code, plus a short explicit ignore list). Run it locally before committing new C++ files so CI does not reject your change for a missing header:
> ```bash
> python3 tools/ci/scripts/check_copyright_headers.py
> ```
> It must be run from the repository root (it checks for `.clang-format` and `LICENSE` in the current directory).

---

## Debug Configuration

### Attaching A Debugger

Because `startOsquery` can fork into a watcher/worker pair (see "Watcher/Worker Split" above), make sure you attach your debugger (gdb, lldb, or your IDE's native debugger) to the **worker** process, not the watcher — the watcher process never proceeds past `if (!runner.isWatcher())` in `osquery/main/main.cpp` into daemon or shell logic. If you are not relying on the watchdog for your current investigation, running with the appropriate disable-watchdog behavior simplifies debugging by keeping a single process to attach to.

Useful entry points to set breakpoints on while debugging the general runtime flow:

| Symbol | File | Purpose |
| --- | --- | --- |
| `osquery::startOsquery` | `osquery/main/main.cpp` | Top-level dispatcher; good first breakpoint to confirm which mode (install/uninstall/daemon/shell) is selected. |
| `osquery::startDaemon` | `osquery/main/main.cpp` | Entered only for the long-running daemon path (scheduler + distributed queries). |
| `osquery::startShell` | `osquery/main/main.cpp` | Entered for interactive/scripted/profile shell runs; decides between `launchIntoShell` and `profile`. |
| `osquery::launchIntoShell` | `osquery/devtools/shell.cpp` (declared in `osquery/devtools/devtools.h`) | Entry into the interactive SQL shell's input loop. |
| `osquery::profile` | `osquery/main/main.cpp` | Entry into the tight query-repeat loop used by `--profile`. |

### Logging As A Debug Tool

Production code in this repository is required to log through glog-style macros rather than raw console output (`LOG(INFO)`, `LOG(WARNING)`, `LOG(ERROR)`, `VLOG(1)` from `<osquery/logger/logger.h>`) — this is an enforced convention, not a suggestion, so raising the verbosity of your own instrumentation should follow the same pattern as existing code such as the `VLOG(1)` call in `startDaemon` when the distributed query service fails to start. When adding temporary debug output while developing, match this style instead of introducing `std::cerr`/`printf`, both because it's consistent with the rest of the tree and because ad hoc console writes in `osquery/`, `plugins/`, or `external/` source are flagged by this repository's own code-review rules.

Flags that increase runtime diagnostic output during local debugging:

- `--verbose` / glog's `-v` style verbosity flags, consumed through the flags machinery in `osquery/core/flags.h` (`FLAG`, `CLI_FLAG`, `HIDDEN_FLAG` macros — see `osquery/main/main.cpp` for examples such as the hidden `profile_delay` flag).
- `.timer ON` inside the interactive shell enables CPU and wall-clock timing output around each statement (implemented via the `rusage`/timer handling described in ../../reference/architecture/osquery-devtools/osquery-devtools.md).
- `.show` inside the shell prints the active flag file, config/logger plugin, database plugin and path, registered extensions, and non-default flags — a fast way to confirm which configuration your debug session actually loaded.

### Debugging Extensions

Since extensions run as separate processes communicating over a Thrift socket, debug them independently from the host shell/daemon:

1. Build and start the extension binary directly (for example a binary built from `external/examples/read_only_table/main.cpp`), which calls `startExtension(name, version)` and then blocks on `runner.waitForShutdown()`.
2. Attach a debugger to that extension process directly, since its table/plugin logic (e.g. `ExampleTable::generate`) executes there, not in the host process.
3. Connect a shell to it with `--connect <socket-path>` to drive it from the host side; failures on the host side surface through the same `shell_callback` formatting path used for local queries, as described in ../../reference/architecture/osquery-devtools/osquery-devtools.md.

### Database-Related Debugging

If you suspect a bug in persisted state rather than in query logic, use `--database_dump` to print every known storage domain (`configurations`, `queries`, `events`, `logs`, `carves`, `distributed`, `distributed_running`, `query_performance`) without needing a separate tool, or switch to `--disable_database` to rule out stale on-disk RocksDB data as the cause entirely. The request protocol between the database core and its active plugin (`get`, `put`, `putBatch`, `remove`, `remove_range`, `scan`, `reset`) and its failure/reset semantics are detailed in ../../reference/architecture/osquery-database/database_core_overview.md.

---

## Where To Go Next

- For the authoritative list of expected toolchain versions and OS-level dependencies, consult ../../getting-started/prerequisites.md.
- For a guided first build-and-run, see ../../getting-started/quick-start.md and ../../getting-started/first-steps.md.
- For the full architecture of the components touched above (core, database, devtools, config, extensions), browse the reference architecture documents such as ../../reference/architecture/osquery-core/osquery-core.md, ../../reference/architecture/osquery-database/osquery-database.md, ../../reference/architecture/osquery-devtools/osquery-devtools.md, and ../../reference/architecture/osquery-extensions/osquery-extensions.md.
- For environment-specific configuration beyond what is covered here, see ./environment.md.
- For the broader development workflow (branching, review, CI expectations), see ../README.md, ../architecture/README.md, ../security/README.md, ../testing/README.md, and ../contributing/guidelines.md.
