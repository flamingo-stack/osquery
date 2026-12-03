ic# Quick Start

This Quick Start gets you from a clone of the `flamingo-stack/osquery` repository to a running `osqueryi` shell that can answer a real SQL query against your own machine's state, plus an "osqueryd: worker"-backed daemon run. osquery is a C++ (cpp), Python, and shell (bash) codebase that compiles into the `osqueryi` interactive shell and the `osqueryd` daemon — there is no package.json or pom.xml in this repository, so everything here is built from CMake and native toolchains rather than a package manager.

> **Note on scope:** This repository graph currently reports no upstream dependency manifests and no downstream consumers pinned to a published artifact (coverage is partial — see `../reference/architecture/ecosystem.md`). Treat this Quick Start as the entry point into the native build, not into a service mesh.

## Before You Start

Review hardware needs and OS-specific notes in `../getting-started/prerequisites.md` before building. At minimum you need a 64-bit Linux, macOS, or Windows machine with a C++ toolchain capable of building the vendored third-party libraries under `libraries/cmake/source/` (augeas, gflags, glog, libaudit, libdevmapper, libgcrypt, libmagic, RocksDB, Thrift, AWS SDK for C++, and others).

| Requirement | Minimum | Recommended |
|---|---|---|
| RAM | 24 GB | 32 GB |
| CPU cores | 6 | 12 |
| Disk | 50 GB | 100 GB |

The RAM and disk figures matter because the build compiles a large set of vendored native dependencies (see the `libraries/cmake/source/` tree) in addition to osquery's own C++ sources.

## TL;DR: 5-Minute Setup

These are the minimal steps to get source on disk and understand what you're building. A full native build of osquery and its vendored dependencies takes considerably longer than five minutes on first run; the five-minute budget here covers cloning, orienting yourself in the tree, and running the available analysis/lint scripts that do not require a full build.

### 1. Clone the Repository

```bash
git clone https://github.com/flamingo-stack/osquery.git
cd osquery
```

### 2. Inspect the Entry Points

The two executables this repository produces are defined in `osquery/main/`:

- `osquery/main/main.cpp` implements `startOsquery(int argc, char* argv[])`, the shared entry point for both the interactive shell and the daemon.
- `osquery/main/main.h` declares `startOsquery`, plus the platform service-install hooks `installService` and `uninstallService` used on Windows.

`startOsquery` decides, at runtime, whether the process becomes:

- **`osqueryi`** — the interactive SQL shell, launched through `startShell`, which calls `osquery::launchIntoShell(argc, argv)` when no watchdog/profile mode is requested.
- **`osqueryd`** — the background daemon, launched through `startDaemon`, which starts the distributed query service (`startDistributed()`) and the schedule run-loop (`startScheduler()`) before waiting for shutdown.

```mermaid
flowchart TD
    Argv["Process Arguments"] --> StartOsquery["startOsquery"]
    StartOsquery --> Init["osquery Initializer"]
    Init --> Watcher["initWorkerWatcher kWatcherWorkerName"]
    Watcher --> Daemon{{"isDaemon?"}}
    Daemon -->|"Yes"| StartDaemon["startDaemon: distributed + scheduler"]
    Daemon -->|"No"| StartShell["startShell: osqueryi or profile mode"]
```

The constant `kWatcherWorkerName` is literally `"osqueryd: worker"` — you will see this process name when the watchdog forks a worker process.

### 3. Run the Repository's Own Checks

Two scripts under `tools/ci/scripts/` are runnable without a full build and are a fast way to confirm your checkout and Python environment are sane:

```bash
# Verify every C/C++ source file carries the required copyright header
python3 tools/ci/scripts/check_copyright_headers.py
```

This script (`tools/ci/scripts/check_copyright_headers.py`) must be run from the repository root — it checks for `.clang-format` and `LICENSE` in the current directory before scanning `.c`, `.h`, `.cpp`, `.m`, and `.mm` files (excluding `libraries` and `osquery/extensions/thrift/gen`) for the standard osquery copyright block.

The CVE-scanning tooling under `tools/ci/scripts/cve/` has its own Python dependencies, pinned in `tools/ci/scripts/cve/requirements.txt` (`nvdlib==0.7.6`, `pygit2==1.13.3`):

```bash
pip install -r tools/ci/scripts/cve/requirements.txt
```

### 4. (Optional) Build the Toolchain Container

If you want a reproducible build environment instead of installing the native toolchain locally, the `tools/ci/Makefile` defines Docker Buildx targets for the `osquery/builder` image, built from `tools/ci/osquery-ubuntu20.04-toolchain.dockerfile`:

```bash
# Build a local, single-platform image (amd64)
make -C tools/ci x86

# Build a local, single-platform image (arm64)
make -C tools/ci arm
```

> The `push` and `container` targets in `tools/ci/Makefile` are multi-platform (`linux/amd64,linux/arm64`) and push to a remote registry — they are not meant for a first local run. Use `x86` or `arm` (matching your host architecture) to load an image into your local Docker daemon.

### 5. Point Yourself at the Architecture Docs

Before diving into any one subsystem, skim `../reference/architecture/README.md` and `../reference/architecture/ecosystem.md` for the full module map. osquery is organized as dozens of focused modules (database, config, events, tables per platform, plugins, utils) rather than one monolith — the Quick Start below exercises a small, representative slice of that map: configuration, the database layer, and a table query.

## Basic "Hello World" Example

Because osquery has no package.json/pom.xml and ships as native C++, the canonical "Hello World" is **running a single SQL query against the live shell or against a minimal extension**, not printing a string. This section shows both the smallest table extension pattern and the smallest shell query — using only code that exists in this repository.

### Option A: The Smallest Possible Extension Table

`external/examples/read_only_table/main.cpp` is the simplest table extension in this repository and is a good model for "Hello World" in osquery terms. It registers a table named `example` with two columns and a `generate()` callback that returns one hard-coded row:

```cpp
class ExampleTable : public TablePlugin {
 private:
  TableColumns columns() const {
    return {
        std::make_tuple("example_text", TEXT_TYPE, ColumnOptions::DEFAULT),
        std::make_tuple(
            "example_integer", INTEGER_TYPE, ColumnOptions::DEFAULT),
    };
  }

  TableRows generate(QueryContext& request) {
    TableRows results;
    auto r = make_table_row();
    r["example_text"] = "example";
    r["example_integer"] = INTEGER(1);
    results.push_back(std::move(r));
    return results;
  }
};

REGISTER_EXTERNAL(ExampleTable, "table", "example");
```

Its `main()` starts an osquery `Initializer` in `ToolType::EXTENSION` mode and calls `startExtension("example", "0.0.1")`:

```cpp
int main(int argc, char* argv[]) {
  osquery::Initializer runner(argc, argv, ToolType::EXTENSION);

  auto status = startExtension("example", "0.0.1");
  if (!status.ok()) {
    LOG(ERROR) << status.getMessage();
    runner.requestShutdown(status.getCode());
  }

  runner.waitForShutdown();
  return runner.shutdown(0);
}
```

Related examples in the same directory show other extension patterns worth reading once this one makes sense:

- `external/examples/config_plugin/main.cpp` — a minimal `ConfigPlugin` (`ExampleConfigPlugin`) returning a static `{"queries":{}}` JSON config.
- `external/examples/writable_table/main.cpp` — a `WritableTable` demonstrating `insert`, `update`, and `delete_` callbacks over an in-memory map.
- `external/examples/string_batch/main.cpp` — a loop that batches strings and logs them through `Registry::call("logger", "filesystem", ...)`.

### Option B: Query the Database Core Directly (Ephemeral Mode)

If you'd rather see "Hello World" as a query result than as an extension, osquery's own `profile()` function in `osquery/main/main.cpp` shows the minimal path from a SQL string to a result set, using the in-memory `ephemeral` database plugin instead of persistent RocksDB storage:

```cpp
osquery::setDatabaseAllowOpen();
osquery::RegistryFactory::get().setActive("database", "ephemeral");

auto dbc = osquery::SQLiteDBManager::get();
osquery::QueryData results;
auto status = osquery::queryInternal(query, results, dbc);
```

This is exactly the code path exercised when you run:

```bash
echo "select 1;" | osqueryi --profile 1
```

The `ephemeral` plugin referenced here is documented in `../reference/architecture/osquery-database/ephemeral_storage_overview.md`: it is a deterministic, process-local, ordered key/value map with no persistence, intended for tests and for `disable_database` mode — which is exactly why `profile()` selects it explicitly rather than touching RocksDB.

### Expected Output

Once you have a built `osqueryi` binary, running it interactively and issuing a real system query looks like this:

```text
$ osqueryi
osquery> SELECT pid, name FROM processes LIMIT 3;
+------+-------------+
| pid  | name        |
+------+-------------+
| 1    | init        |
| 2    | kthreadd    |
| 1000 | osqueryd    |
+------+-------------+
osquery> .exit
```

For the extension example above, loading `external/examples/read_only_table` and then querying it would show the single hard-coded row:

```text
osquery> SELECT * FROM example;
+--------------+----------------+
| example_text | example_integer|
+--------------+----------------+
| example      | 1              |
+--------------+----------------+
```

For the `check_copyright_headers.py` script, a clean checkout prints nothing and exits `0`; a checkout with a missing header prints a list of offending files and exits `1`:

```text
The following source files do not contain the required copyright header:
	osquery/some/new_file.cpp
```

### What Just Happened

```mermaid
sequenceDiagram
    participant User
    participant Shell as osqueryi
    participant Init as startOsquery
    participant DB as Database Core
    participant Table as processes Table

    User->>Shell: SELECT pid, name FROM processes LIMIT 3
    Shell->>Init: startShell (no watchdog/profile)
    Init->>DB: queryInternal via SQLiteDBManager
    DB->>Table: generate(QueryContext)
    Table-->>DB: QueryData rows
    DB-->>Shell: Result set
    Shell-->>User: Rendered table
```

The database layer in that flow is `osquery/database/database.cpp` (documented in `../reference/architecture/osquery-database/database_core_overview.md`), which dispatches through the `DatabasePlugin` registry to either the persistent `rocksdb` plugin or the `ephemeral` fallback, depending on the `database_path`, `db_path`, and `disable_database` flags.

## Next Steps

Once the basic shell or extension example runs, these are reasonable next stops:

- Read `../getting-started/introduction.md` for the project's broader purpose and how this repository fits the organization's tooling.
- Work through `../getting-started/prerequisites.md` and `../getting-started/first-steps.md` for a fuller environment setup and your first guided task.
- Read `../development/README.md` and `../development/setup/environment.md` before changing code, then `../development/setup/local-development.md` for day-to-day local iteration.
- Study `../development/architecture/README.md` for how the pieces fit together beyond this Quick Start's narrow slice.
- Review `../development/security/README.md` and `../development/testing/README.md` before submitting changes, and `../development/contributing/guidelines.md` for how contributions are structured.
- Dig into the database layer in detail via `../reference/architecture/osquery-database/database_core.md` and `../reference/architecture/osquery-database/ephemeral_storage.md`.
- Browse platform-specific table implementations such as `../reference/architecture/osquery-tables-applications-chrome/osquery-tables-applications-chrome.md`, `../reference/architecture/osquery-tables-applications-darwin/osquery-tables-applications-darwin.md`, `../reference/architecture/osquery-tables-applications-jetbrains/osquery-tables-applications-jetbrains.md`, and `../reference/architecture/osquery-tables-applications-vscode/osquery-tables-applications-vscode.md` to see how real tables (beyond the "Hello World" example) are structured.
- If you plan to write your own extension, compare the four patterns in `external/examples/` (`config_plugin`, `read_only_table`, `string_batch`, `writable_table`) before starting.

> This project does not use GitHub Issues or GitHub Discussions. Questions, support, and community discussion happen on the OpenMSP Slack community (https://www.openmsp.ai/).
