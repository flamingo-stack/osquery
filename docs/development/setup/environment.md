## Development Environment Setup

This guide walks through preparing a local machine to build, run, and modify **osquery** in the `flamingo-stack/osquery` repository — a C++ (with Python tooling and Bash scripts) operating-system instrumentation framework that exposes an operating system as a relational database queried over SQL. It covers IDE recommendations, required tools, environment variables used during development, and recommended editor extensions.

> This repository does not publish a package.json, pom.xml, CLI bootstrap script, or docker-compose file in the material available to this guide. Setup here is therefore based on the CMake/C++ build layout, the vendored `libraries/cmake/source/*` third-party dependencies, and the Python-based CI tooling under `tools/ci/scripts/cve`.

### How This Repository Fits the Wider Ecosystem

The code-graph currently reports this repository as **unknown role** with no recorded upstream dependencies pinned by manifest and no recorded downstream consumers. Coverage is **partial**: an empty consumer list does not prove nothing in the organization depends on osquery, only that no fresh graph snapshot currently shows such a dependency.

```mermaid
flowchart LR
    r1["osquery (flamingo-stack/osquery)"]
```

Within the OpenFrame platform, this repository hosts osquery's core engine plus the `openframe/` integration layer (`openframe_authorization_manager.cpp`, `openframe_encryption_service.cpp`, `openframe_machine_id_provider.cpp`, `openframe_token_extractor.cpp`, `openframe_token_refresher.cpp`), which binds the OpenFrame platform's authorization and token flows into the osquery process. Because the ecosystem graph has no fresh snapshot for the OpenFrame side here, treat any cross-repository relationship as informational, not confirmed by the graph.

---

## Required Development Tools

osquery is a native C++ project built with CMake and vendors most of its third-party libraries under `libraries/cmake/source/`. At minimum you need:

| Tool | Purpose | Notes |
| --- | --- | --- |
| A C++ compiler toolchain | Compile `osquery/*`, `plugins/*`, `external/*` | GCC/Clang on Linux and macOS, MSVC on Windows, matching the platform directories seen under `libraries/cmake/source/*/generated/{linux,macos,windows}` |
| CMake | Build-system generator | The vendored libraries (augeas, gflags, glog, libaudit, libgcrypt, librdkafka, rocksdb, thrift, util-linux, and others) are all organized as CMake package sources under `libraries/cmake/source/` |
| Git | Source control and submodule management | Needed to clone the repository and any vendored submodules referenced by the CMake library sources |
| Python 3 with `pip` | Run CI and CVE-scanning tooling | Required to install `tools/ci/scripts/cve/requirements.txt` |
| A POSIX shell or PowerShell | Run build and developer scripts | osquery ships both POSIX (`osquery/core/posix/*`) and Windows (`osquery/core/windows/*`) platform code paths |

### Python Tooling Dependencies

The CI CVE-scanning tool (documented in [`tools-ci-cve`](../../reference/architecture/tools-ci-cve/tools-ci-cve.md) and its [`third_party_libraries_cves_scanner`](../../reference/architecture/tools-ci-cve/third_party_libraries_cves_scanner.md) and [`github_api`](../../reference/architecture/tools-ci-cve/github_api.md) components) depends on two pinned Python packages declared in `tools/ci/scripts/cve/requirements.txt`:

```text
nvdlib==0.7.6
pygit2==1.13.3
```

Install them into a virtual environment before working on CVE-scanning tooling:

```bash
python3 -m venv .venv
source .venv/bin/activate
pip install -r tools/ci/scripts/cve/requirements.txt
```

> On Windows, activate the virtual environment with `.venv\Scripts\activate` in PowerShell instead of `source .venv/bin/activate`.

### Platform-Specific Build Inputs

The vendored library sources are generated per-platform and per-architecture. The directory layout under `libraries/cmake/source/` makes the supported build targets explicit, for example:

- `libraries/cmake/source/gflags/generated/{linux,macos,windows}/{aarch64,x86_64}/...`
- `libraries/cmake/source/glog/generated/{linux,macos,windows}/{aarch64,x86_64}/...`
- `libraries/cmake/source/augeas/generated/{linux,macos}/{aarch64,x86_64}/...`
- `libraries/cmake/source/util-linux/generated/{aarch64,x86_64}/...` (Linux only)

This confirms the project targets Linux, macOS, and Windows on both `x86_64` and `aarch64`. When setting up a development environment, match your host platform and architecture against these generated configuration directories — they are what the CMake build consumes, and picking the wrong one is a common source of configuration mismatches. See the reference architecture pages for [`gflags`](../../reference/architecture/gflags/gflags.md) and [`glog`](../../reference/architecture/glog/glog.md) for more on how these vendored libraries are wired into the build.

---

## Recommended IDE Setup

Because this is primarily a large C++ codebase with CMake as the build system, prioritize IDEs and editors with first-class C++ and CMake support, plus Python support for the CI tooling.

### Primary Recommendation: An IDE With Native CMake + C++ Support

Choose an editor that can index a C++ project of this size (over a thousand C/C++ translation units across `osquery/`, `plugins/`, `external/`, and `libraries/cmake/source/`) and that understands CMake-generated compile commands:

- Enable **clangd** or an equivalent language server so cross-file navigation works across `osquery/core`, `osquery/config`, `osquery/database`, and the vendored libraries.
- Point the language server at a `compile_commands.json` generated by your CMake configure step so headers resolved from `libraries/cmake/source/*/generated/...` are found correctly.
- Configure the IDE to treat `osquery/core/tables.h`, `osquery/core/sql/*`, and similar headers as project headers rather than external/system headers, since they are heavily cross-referenced.

### Why This Matters For This Repository

The codebase enforces structural conventions that are easiest to catch with IDE tooling rather than after the fact:

- Every production `.cpp`/`.h` file under `osquery/`, `plugins/`, and `external/` must open with the canonical osquery copyright/SPDX header and wrap its definitions in `namespace osquery { ... }`.
- Fallible functions return `osquery::Status` (`Status::success()` / `Status::failure(...)` / `Status(code, message)`) rather than throwing exceptions.
- Diagnostics go through `LOG(INFO)`, `LOG(WARNING)`, `LOG(ERROR)`, or `VLOG(1)` from `<osquery/logger/logger.h>`, never `std::cout`/`std::cerr`/`printf` in production code.
- Plugins self-register with `REGISTER_INTERNAL(...)` or `REGISTER_EXTERNAL(...)` at file scope — see `external/examples/config_plugin/main.cpp` and `external/examples/read_only_table/main.cpp` for the pattern.
- Command-line flags use `FLAG`, `CLI_FLAG`, or `HIDDEN_FLAG` macros (see the `SHELL_FLAG`, `HIDDEN_FLAG`, and `CLI_FLAG` declarations in `osquery/main/main.cpp`), never raw gflags `DEFINE_*`.
- Named constants use `kPascalCase` (for example `kWatcherWorkerName` in `osquery/main/main.cpp`), not `ALL_CAPS`.
- Platform-specific code is guarded with `#ifdef WIN32` / `#ifndef WIN32`, matching the `#ifdef WIN32` guard around `<io.h>` at the top of `osquery/main/main.cpp`.

A real-time linter or a pre-commit check that flags missing namespaces, missing headers, or `std::cerr` usage in `osquery/`, `plugins/`, or `external/` files will save review cycles. These same checks are enforced by the repository's active code-review rules (`OSQUERY-001` through `OSQUERY-010-2`).

> The `openframe/` integration files are flagged as needing cleanup against these same conventions (missing headers, missing namespace wrapping, and exception usage). Avoid copying patterns from `openframe/openframe_token_extractor.cpp` or `openframe/openframe_token_refresher.cpp` into new `osquery/`, `plugins/`, or `external/` code; follow the `Status`-based, namespaced, macro-registered pattern used in `osquery/main/main.cpp` instead.

### Editor Extensions / Plugins

Regardless of which editor you use, install extensions that cover:

- **C/C++ language support** with clangd or an equivalent indexer, configured against the project's generated `compile_commands.json`.
- **CMake language support**, so changes to CMake files in `libraries/cmake/source/*` and the top-level build are syntax-checked and navigable.
- **Python language support**, for editing and debugging `tools/ci/scripts/cve/requirements.txt`-based tooling and other Python under `tools/`.
- **EditorConfig / clang-format integration**, so that whitespace and brace style stay consistent with the surrounding `osquery/` code, which already follows a uniform style across `osquery/core`, `osquery/config`, and `osquery/database`.
- **Shell script linting**, since the repository ships Bash tooling (`bash` is one of the indexed languages alongside `cpp` and `python`).

---

## Environment Variables for Development

The codebase exposes CLI flags rather than ad-hoc environment variables for most runtime configuration — flags like `database_path`, `db_path`, `disable_database`, `database_dump`, `config_path`, `config_plugin`, `config_check`, `config_dump`, `config_refresh`, and `config_accelerated_refresh` are documented in the [Database Core](../../reference/architecture/osquery-database/database_core_overview.md) and [Osquery Config](../../reference/architecture/osquery-config/osquery-config.md) reference pages, and are set on the command line or in a flagfile rather than through shell environment variables.

That said, a few conventional variables matter for the local toolchain itself:

| Variable | Used For |
| --- | --- |
| `PATH` | Must include your CMake and compiler toolchain binaries so the build system and your IDE's language server can find them. |
| `OSQUERY_HOME` | Referenced as the base directory the `config_path` flag's default (`osquery.conf`) is resolved against, per the [Plugins Config](../../reference/architecture/plugins-config/plugins-config.md) reference documentation. Set it in your shell profile if you want to run a locally built binary against a non-default configuration root. |

When working with the Python virtual environment for CI tooling, remember that `source .venv/bin/activate` modifies `$PATH` and sets `$VIRTUAL_ENV` for the duration of your shell session; deactivate with `deactivate` when you are done.

> Because no `.env` file, docker-compose file, or CLI bootstrap script was found in this repository's verified facts, there is no standard set of application-level environment variables to export before building osquery. Configuration is driven by CLI flags and the JSON configuration file resolved via `config_path`, not by environment variables.

---

## Core Source Areas to Know Before You Start

Before diving into a specific area, it helps to know where to look:

```mermaid
flowchart TD
    Main["osquery/main/main.cpp"] --> Core["osquery/core"]
    Main --> Config["osquery/config/config.cpp"]
    Main --> Database["osquery/database/database.cpp"]
    Core --> Tables["osquery/core/tables.cpp"]
    Config --> Plugins["plugins/config/filesystem_config.cpp"]
    Database --> Ephemeral["osquery/database/ephemeral.cpp"]
    OpenFrame["openframe/*"] --> Core
```

- **Entry point**: `osquery/main/main.cpp` and `osquery/main/main.h` define `startOsquery()`, the shell/daemon dispatch (`startDaemon`, `startShell`), and service install/uninstall hooks (`installService`, `uninstallService`).
- **Configuration**: `osquery/config/config.cpp` and `osquery/config/packs.h` implement configuration load, refresh, and pack scheduling, described in the [Osquery Config](../../reference/architecture/osquery-config/osquery-config.md) reference doc; the filesystem-backed provider and parser plugins live under `plugins/config/`, described in [Plugins Config](../../reference/architecture/plugins-config/plugins-config.md).
- **Database abstraction**: `osquery/database/database.cpp` implements the `DatabasePlugin` registry described in [Database Core](../../reference/architecture/osquery-database/database_core_overview.md); the in-memory fallback is `osquery/database/ephemeral.cpp`, described in [Ephemeral Storage](../../reference/architecture/osquery-database/ephemeral_storage_overview.md).
- **OpenFrame integration**: `openframe/openframe_authorization_manager.cpp`, `openframe/openframe_encryption_service.cpp`, `openframe/openframe_machine_id_provider.cpp`, `openframe/openframe_token_extractor.cpp`, and `openframe/openframe_token_refresher.cpp` bridge osquery into the OpenFrame platform's authorization and token lifecycle.
- **Extension examples**: `external/examples/config_plugin/main.cpp`, `external/examples/read_only_table/main.cpp`, `external/examples/writable_table/main.cpp`, and `external/examples/string_batch/main.cpp` are minimal, working references for writing new table or config plugins using `REGISTER_EXTERNAL`.

---

## Verifying Your Setup

A practical smoke test once your toolchain is configured:

1. Confirm your compiler and CMake are on `$PATH`.
2. Configure the project with CMake so a `compile_commands.json` is produced, and point your IDE's language server at it.
3. Open `osquery/main/main.cpp` in your IDE and confirm that symbols like `osquery::Initializer`, `startDaemon`, and `startShell` resolve without errors — this validates that your IDE is correctly indexing the `osquery/core` headers it depends on.
4. Create and activate a Python virtual environment, then install `tools/ci/scripts/cve/requirements.txt` to confirm Python tooling works.
5. Open one of the example extensions, such as `external/examples/read_only_table/main.cpp`, and confirm your IDE resolves `osquery/core/system.h`, `osquery/sdk/sdk.h`, and `osquery/sql/dynamic_table_row.h`.

Once your environment resolves these core headers and the Python requirements install cleanly, you are ready to move on to day-to-day local development workflows, covered in [Local Development](./local-development.md).

For a broader orientation on the repository's structure and components, see the [Architecture Overview](../../reference/architecture/README.md) and the [Ecosystem](../../reference/architecture/ecosystem.md) reference pages. For contribution conventions enforced on this repository (namespacing, `Status` returns, logging macros, flag macros, and registration macros), see [Contributing Guidelines](../contributing/guidelines.md).
