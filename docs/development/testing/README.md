## Testing

osquery is built almost entirely in C++ (with Python used for release tooling and integration scaffolding) and is organized as a CMake project. Tests run through CTest, GoogleTest, and dedicated Python test scripts, with CI wiring that builds and verifies macOS and Windows clients on every pull request. This document describes how test code is organized in `flamingo-stack/osquery`, how to run it locally and in CI, how to add new tests, and what coverage the project expects before a change merges.

> The repository graph (`get_repo_ecosystem`) shows osquery publishes no artifact pinned by another repository, and no repository is recorded consuming it — coverage is partial, so this is not proof nothing depends on it. Treat this repository's tests as self-contained: they validate osquery's own tables, core services, and plugins, not a downstream integration contract.

---

### Test Structure And Organization

Tests live close to the code they exercise, under `tests/` subdirectories inside each module, plus a few repository-wide test harnesses.

#### Unit Tests (GoogleTest, `osquery/**/tests/`)

Most C++ components ship a `tests/` folder beside their implementation. Examples visible in this repository:

- `osquery/carver/tests/carver_tests.cpp` — tests the file carving subsystem (`Carver`, `CarverRunner`), covering carve scheduling, expiration, compression/decompression round-trips, and failure paths for missing files.
- `osquery/config/tests/config_tests.cpp` — tests `Config`, including JSON validation, nested-object depth limits, oversized configs, comment stripping, schedule denylisting, and pack lifecycle.
- `osquery/config/tests/packs.cpp` — tests `Pack` restriction logic (platform, version, shard, discovery queries, splay).
- `osquery/config/tests/test_utils.cpp` / `test_utils.h` — shared fixtures that load example pack/config JSON from the test config directory (`getExamplePacksConfig()`, `getUnrestrictedPack()`, etc.).
- `osquery/core/tests/flags_tests.cpp` — tests the `Flag`/`FLAG_ALIAS` wrappers (gflags bridging, alias type casting, platform bitmask checks).
- `osquery/core/tests/posix/permissions_tests.cpp` — POSIX-only tests for `DropPrivileges`, including multi-threaded privilege drop scenarios (skipped automatically when not running as root).
- `osquery/core/tests/process_tests.cpp` — `PlatformProcess` tests that actually fork/launch worker and extension child processes and check argument propagation.
- `osquery/core/tests/query_performance_tests.cpp` — tests `QueryPerformance` CSV (de)serialization.
- `osquery/core/tests/query_tests.cpp` — tests `Query`, result diffing, counters, and the scheduled-query epoch/SQL-change detection logic.

These tests use the standard GoogleTest fixture pattern (`class ...Tests : public testing::Test`), with `SetUp()`/`TearDown()` handling temporary directories (via `boost::filesystem`) and registry/database initialization.

#### Shared Test Harness (`tests/`)

The top-level `tests/` directory provides the harness every GoogleTest binary links against:

- `tests/test_util.cpp` / `tests/test_util.h` define `initTesting()` and `shutdownTesting()`, which set up a per-user temporary working directory (`kTestWorkingDirectory`), point core flags (`FLAGS_database_path`, `FLAGS_extensions_socket`, `FLAGS_extensions_autoload`) at that directory, disable logging noise, and call `platformSetup()` / `registryAndPluginInit()` / `initDatabasePluginForTesting()`. It also exposes `getOsqueryScheduledQuery()` and `genRows()` helpers used across test files.
- `tests/CMakeLists.txt` builds the `tests_helper` library from `test_util.cpp`, linking it against `osquery_cxx_settings`, `osquery_core`, `osquery_config`, `osquery_database`, `osquery_filesystem`, `osquery_process`, `osquery_sql`, `osquery_utils`, `specs_tables`, `thirdparty_boost`, and `thirdparty_googletest_headers`. It conditionally adds `integration/tables` and generates the helper target only when `OSQUERY_BUILD_TESTS` is enabled.
- `tests/cppcheck/CMakeLists.txt` wires up static analysis: it locates `cppcheck`, requires `CMAKE_EXPORT_COMPILE_COMMANDS`, and defines a `cppcheck` custom target that runs against the full project (excluding `libraries/`, `libs/src/`, `installed_formulas/`, and `openssl/`) using `tests/cppcheck/suppressions_list.txt` for known-safe suppressions.

#### Python Integration Tests (`tools/tests/`)

Full-binary integration tests drive the built `osqueryd` binary through Python:

- `tools/tests/CMakeLists.txt` defines `osqueryToolsTestsMain()`, which copies config fixtures into `TEST_CONFIGS_DIR` and (when `OSQUERY_BUILD_TESTS` is on) generates Python-driven CTest entries via `generatePythonTests()`.
- Registered tests include `tools_tests_testosqueryd` (`test_osqueryd.py`), `tools_tests_testosqueryi` (`test_osqueryi.py`), and `tools_tests_testrelease` (`test_release.py`, run with `--build_dir` and `--verbose`). On Linux, `tools_tests_testfschangestable` (`test_docker_container_fs_changes_table.py`) is added as well.
- Each Python test gets a 300-second timeout (`set_tests_properties(... TIMEOUT 300)`) and runs with `PYTHONPATH` set to `OSQUERY_PYTHON_PATH`, invoking `OSQUERY_PYTHON_EXECUTABLE -u <script>.py`.
- Supporting scaffolding (`test_base.py`, `utils.py`, `test_http_server.py`) and a copy of the codegen scripts are staged into the build directory so integration tests can generate table code and launch an HTTP server fixture.

#### Release Schema Exporter Tests (`tools/codegen/`)

The release pipeline's schema exporter has its own standalone unit test, run independently of CMake:

```bash
python -B -m unittest discover -s tools/codegen -p test_release_schema.py -v
```

This is wired into both `.github/workflows/release.yml` and `.github/workflows/test.yml` as the `schema_test` job, using Python 3.12 (`actions/setup-python@v5`).

#### Static Analysis Suite

`tests/cppcheck/` is a parallel "test" concern: it is not a functional test, but a required static-analysis pass checked into the test tree, driven by the same CMake configuration.

---

### Running Tests

#### Prerequisites

Building and testing osquery requires a full C++ toolchain. The release and test workflows (`.github/workflows/release.yml`, `.github/workflows/test.yml`) show the dependencies this repository actually builds with:

- **macOS**: `brew install ccache git git-lfs cmake python clang-format flex bison cppcheck`, plus Xcode Command Line Tools.
- **Windows**: Visual Studio 2022 build tools (`microsoft/setup-msbuild@v2`, `ilammy/msvc-dev-cmd@v1`), Python 3.12.
- Both platforms configure with CMake and build with `cmake --build`.

Refer to `../../getting-started/prerequisites.md` and `../setup/environment.md` for the full local environment setup.

#### Configuring And Building

A typical local build (matching the CI steps in `.github/workflows/test.yml`) looks like this on macOS/Linux:

```bash
mkdir -p build && cd build
cmake \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=clang \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DOSQUERY_VERSION="5.9.1" \
  ..
cmake --build . -j "$(sysctl -n hw.ncpu)"
```

On Windows, the equivalent CI step uses the Visual Studio generator:

```bat
mkdir build
cd build
cmake -G "Visual Studio 17 2022" -A x64 -DOSQUERY_VERSION="5.9.1" ..
cmake --build . --config RelWithDebInfo -j10
```

`OSQUERY_BUILD_TESTS` must be enabled for `tests/CMakeLists.txt` and `tools/tests/CMakeLists.txt` to register their CTest targets (`testsMain()` and `osqueryToolsTestsMain()` both gate on it).

#### Running The GoogleTest Suite

Once configured with tests enabled, GoogleTest binaries are discovered by CTest and can be run with the standard `ctest` invocation from the build directory, or by running an individual test binary directly (each test file above compiles into its own executable via the project's CMake test macros, e.g. the carver, config, and core test binaries).

#### Running The Schema Exporter's Unit Tests

```bash
python -B -m unittest discover -s tools/codegen -p test_release_schema.py -v
```

This is the fastest feedback loop for changes to the release schema exporter and requires no C++ build — it runs standalone, as the `schema_test` job in both `.github/workflows/test.yml` and `.github/workflows/release.yml` demonstrates.

#### Running Python Integration Tests

Integration tests run through CTest once `tools/tests/CMakeLists.txt` has generated them (`generatePythonTests()`); each test shells out to `OSQUERY_PYTHON_EXECUTABLE -u <script>.py --verbose --build <CMAKE_BINARY_DIR> --test-configs-dir <TEST_CONFIGS_DIR>`. `tools_tests_testrelease` additionally takes `--build_dir=<CMAKE_BINARY_DIR>`.

#### What CI Runs On Every Pull Request

`.github/workflows/test.yml` ("OSQuery Test") triggers on pull requests targeting `master` (ignoring pure Markdown changes) and runs three jobs:

1. **`schema_test`** — runs the Python unit tests for the release schema exporter on `ubuntu-latest`.
2. **`build_macos`** — a matrix over macOS x86-64 and ARM64 (`macos-15-intel`, `macos-15`), building with ccache, then running **`Verify built table schema`**: it exports the CMake-selected `.table` files to JSON via `tools/codegen/release_schema.py variant`, passing `--native-specs build/specs/native_specs.txt`, `--foreign-specs build/specs/foreign_specs.txt`, the platform/architecture, a `pr-test` release tag, and the built `osqueryd` binary. This step fails the build if the exported schema's SELECTs do not match the compiled binary's actual table columns, versions, and aliases.
3. **`build_windows`** — builds on `windows-2022` with MSBuild/CMake and runs the same schema verification step against `build/osquery/RelWithDebInfo/osqueryd.exe`.

A final **`all-checks`** job runs with `if: always()` and fails the pull request if any of the three upstream jobs failed or was cancelled — this is the single required status for the test workflow.

The release workflow (`.github/workflows/release.yml`) runs the same `schema_test`, `build_macos`, and `build_windows` jobs (plus `create_universal_macos`, signing, and the final `release` job that aggregates schema variants) on pushes to `master` and on manual `workflow_dispatch` with an explicit version.

> Schema verification is a correctness gate, not a documentation step: `release_schema.py variant` actually issues SELECTs against the built binary to confirm declared columns, versions, and aliases are real, before the exported JSON is trusted as part of a release.

---

### Writing New Tests

#### Where To Put A New Test

Follow the existing per-module convention: add a `tests/` subdirectory next to the code under test (mirroring `osquery/carver/tests/`, `osquery/config/tests/`, `osquery/core/tests/`) and name the file `<topic>_tests.cpp` or, for grouped fixtures, `<topic>.cpp` (as `osquery/config/tests/packs.cpp` does). Platform-specific tests go in a `posix/` or `windows/` subfolder, as seen in `osquery/core/tests/posix/permissions_tests.cpp`.

#### Conventions To Follow

The active code-review rules for this repository (scoped to `osquery/**/*.cpp` and `tests/**/*.cpp`) enforce the following, and new test code should match the style already used by `osquery/carver/tests/carver_tests.cpp`, `osquery/config/tests/config_tests.cpp`, and `tests/test_util.cpp`:

| Rule | Requirement |
|------|-------------|
| Copyright header | Every new `.cpp`/`.h` file starts with the canonical osquery copyright/SPDX block (see the top of any existing test file for the exact text). |
| Namespace | Test code lives inside `namespace osquery { ... }`. |
| Error handling | Fallible helpers return `osquery::Status` (`Status::success()` / `Status::failure("message")`), not exceptions, in production code under `osquery/`. |
| Logging | Diagnostics use `LOG(INFO)` / `LOG(WARNING)` / `LOG(ERROR)` / `VLOG(1)` from `<osquery/logger/logger.h>`, never `std::cout`/`std::cerr`, in production and plugin code. |
| Plugin registration | New plugins self-register with `REGISTER_INTERNAL(...)` or `REGISTER_EXTERNAL(...)` at file scope, as `external/examples/config_plugin/main.cpp` and `external/examples/read_only_table/main.cpp` do. |
| Flags | New CLI/runtime flags use `FLAG`, `CLI_FLAG`, or `HIDDEN_FLAG` macros (see `osquery/core/tests/flags_tests.cpp`), never raw gflags `DEFINE_*`. |
| Constants | File-scope constants use `kPascalCase` (e.g. `kTestCarveNamePrefix`, `kFakeDirectoryName`). |
| File-local helpers | Keep file-local constants/helpers in an anonymous namespace or mark them `static`. |
| Platform guards | Use `#ifdef WIN32` / `#ifndef WIN32` (not `_WIN32`), matching `osquery/core/tests/posix/permissions_tests.cpp` and `tests/test_util.cpp`. |

#### Fixture Pattern

New GoogleTest fixtures should follow the pattern used throughout the test tree:

```cpp
class MyFeatureTests : public testing::Test {
 public:
  MyFeatureTests() {
    platformSetup();
    registryAndPluginInit();
    initDatabasePluginForTesting();
  }

 protected:
  void SetUp() override {
    // create a temporary working directory, e.g. with boost::filesystem
  }

  void TearDown() override {
    // remove the temporary working directory
  }
};

TEST_F(MyFeatureTests, test_something_specific) {
  // Arrange, Act, Assert — use EXPECT_* for soft checks, ASSERT_* when
  // continuing after failure is unsafe (as carver_tests.cpp and
  // config_tests.cpp both do).
}
```

For table or event-subscriber tests, reuse `genRows()` from `tests/test_util.h` to pull all rows out of a generator-based table rather than reimplementing the `RowGenerator` plumbing.

For config/pack tests, reuse the fixtures in `osquery/config/tests/test_utils.h` (`getExamplePacksConfig()`, `getUnrestrictedPack()`, `getPackWithDiscovery()`, `getPackWithValidDiscovery()`, `getPackWithFakeVersion()`) instead of hand-writing JSON fixtures, and read fixture files via `getTestConfigDirectory()` so tests work from both the source tree and the build tree.

#### Adding A New Python Integration Test

To add a Python-driven integration test under `tools/tests/`, register it in `tools/tests/CMakeLists.txt` via the `addPythonTest()` CMake function (`NAME`, `SCRIPT`, and either `ARGS` or `EXTRA_ARGS`); it will inherit the standard 300-second timeout and the `--build` / `--test-configs-dir` arguments. Place the script's dependencies (fixtures, helper modules) alongside the existing `test_base.py` / `utils.py` pattern so `preparePythonTestsEnvironment()` can copy them into the build directory.

#### Adding A New CI-Verified Table

Any new or changed table that is covered by the release schema exporter should keep passing `tools/codegen/release_schema.py variant`: the exporter issues SELECTs against the built binary and will fail the `build_macos` / `build_windows` jobs in `.github/workflows/test.yml` if a declared column, version, or alias does not match what the compiled table actually returns. If you add or modify exporter logic itself, extend `tools/codegen/test_release_schema.py` and verify it with:

```bash
python -B -m unittest discover -s tools/codegen -p test_release_schema.py -v
```

#### Pull Request Expectations

`.github/PULL_REQUEST_TEMPLATE.md` sets the baseline contributor checklist for every pull request, including:

- Format the code using the `format_check` target, and use the `format` target to fix formatting before committing.
- Ensure the pull request contains a single logical change.
- **Ensure the pull request contains tests for the changes being submitted.**
- Describe the changes in detail and link related context.

The template also documents what reviewers look for: reuse of common utilities under `osquery/utils`, modern C++ patterns, no memory/file-descriptor leaks (check every early return and destructor), no C-style casts (`static_cast` only), minimal includes, and `Status`/`LOG(N)` messages without trailing punctuation or contractions. See `../contributing/guidelines.md` for the broader contribution workflow.

---

### Coverage Requirements

This repository does not enforce a numeric code-coverage percentage gate in the material available (no coverage threshold configuration was found in the test or release workflows). Coverage is instead enforced structurally, through required CI checks that must all pass before merge:

- **`schema_test`** must pass — the release schema exporter's own unit tests (`tools/codegen/test_release_schema.py`) must be green.
- **`build_macos`** must pass on both `macos-15-intel` (x86-64) and `macos-15` (ARM64) — including the **schema verification step**, which fails the build if any table's SELECT behavior diverges from its declared schema.
- **`build_windows`** must pass on `windows-2022`, including the same schema verification against the Windows binary.
- **`all-checks`** aggregates the above (`.github/workflows/test.yml`): if any job result is `failure` or `cancelled`, the aggregate check fails, blocking merge.

> Because `all-checks` uses `if: always()` and inspects `needs.*.result`, a cancelled run is treated the same as a failing one — there is no silent skip.

In practice, this means:

1. **Every new table or query capability needs an exportable, verifiable schema.** The `release_schema.py variant` step is a functional smoke test that actually runs SELECTs against the built binary, so a new table without correct columns/aliases/version metadata will fail CI on both macOS and Windows.
2. **Every behavioral change needs a corresponding unit test** in the matching `tests/` directory, per the Pull Request template's explicit checklist item, even though no automated line/branch coverage percentage is computed.
3. **Static analysis is a standing expectation**, not optional: `tests/cppcheck/CMakeLists.txt` wires `cppcheck` into the CMake build (when `CMAKE_EXPORT_COMPILE_COMMANDS` is enabled), checked against `tests/cppcheck/suppressions_list.txt`, which currently exempts `libraries/`, `libs/src/`, `installed_formulas/`, and `openssl/` from analysis.
4. **Formatting is checked, not just style-suggested.** The pull request template requires running the `format_check` target before submitting, and `format` to fix violations.

For architectural context on the components most heavily covered by the test files referenced above — the database layer that `initDatabasePluginForTesting()` exercises — see `../../reference/architecture/osquery-database/database_core_overview.md` and `../../reference/architecture/osquery-database/ephemeral_storage_overview.md`. For how this repository fits the broader OpenFrame/Flamingo system, see `../../reference/architecture/ecosystem.md`.
