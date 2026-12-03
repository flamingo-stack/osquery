## Contributing to Osquery (Flamingo / OpenFrame)

Thank you for your interest in contributing to `flamingo-stack/osquery`. This repository is a C++ (with Python and Bash tooling) operating-system instrumentation framework that exposes host state as SQL-queryable tables, extended here with an `openframe/` integration layer that binds the OpenFrame platform's authorization and token flows into the osquery process.

This document covers how to set up a development environment, the branch and pull request workflow, code style and conventions enforced by automated review, how to run and write tests, how to report a security issue, and where to find more documentation.

---

## Community First

This repository does not use GitHub Issues or GitHub Discussions. Discussion about a change, a feature idea, or a question about the codebase belongs on the **OpenMSP Slack community**, not in an issue tracker:

- Join: [OpenMSP Slack invite](https://join.slack.com/t/openmsp/shared_invite/zt-36bl7mx0h-3~U2nFH6nqHqoTPXMaHEHA)
- Website: [https://www.openmsp.ai/](https://www.openmsp.ai/)

Pull requests at [flamingo-stack/osquery/pulls](https://github.com/flamingo-stack/osquery/pulls) are the only place a change is tracked once work starts. Before starting significant work, consider discussing it on Slack first so it aligns with the project's direction.

---

## Setting Up a Development Environment

Full, authoritative setup instructions live in the development docs — follow those rather than duplicating steps here:

- [Environment Setup](./docs/development/setup/environment.md) — required toolchain (C++ compiler, CMake, Git, Python 3 with `pip`), platform-specific build inputs, recommended IDE/editor configuration, and the environment variables that matter for local builds.
- [Local Development](./docs/development/setup/local-development.md) — cloning the repository, hardware requirements, repository layout, building with CMake, the Docker-based build container (`tools/ci/Makefile`), running the shell/daemon locally, hot-reload-style iteration, and debugging guidance.
- [Testing](./docs/development/testing/README.md) — how the test suites are organized and run.

### Hardware Requirements

Building osquery compiles a large C++ tree together with a sizeable set of vendored third-party libraries. Per the local development guide:

| Resource | Minimum | Recommended |
| --- | --- | --- |
| RAM | 24GB | 32GB |
| CPU cores | 6 | 12 |
| Disk | 50GB | 100GB |

Insufficient RAM is the most common cause of out-of-memory failures during parallel linking of the daemon and shell binaries.

### Quick Clone

```bash
git clone https://github.com/flamingo-stack/osquery.git
cd osquery
```

From there, follow [Environment Setup](./docs/development/setup/environment.md) to configure your toolchain and [Local Development](./docs/development/setup/local-development.md) to produce and run a build. Before contributing, also read [Prerequisites](./docs/getting-started/prerequisites.md), [Quick Start](./docs/getting-started/quick-start.md), [Introduction](./docs/getting-started/introduction.md), and [First Steps](./docs/getting-started/first-steps.md) if you are new to the project.

---

## Development Workflow

### Target Branch

Pull requests target `master`. Both the test workflow and the release workflow are wired to `master`: the test workflow runs on every pull request against `master`, and the release workflow runs on pushes to `master` (plus a manual dispatch for tagging a release). Because a push to `master` is a release event, keep that in mind when deciding whether a change is ready to land.

### Branch Naming

Choose a branch name that describes the change concisely. A few prefixes are **reserved by this repository's own automation** and must not be reused for manual feature branches, since the code-graph and documentation workflows treat them specially:

- `ai-fix/` — automated fix branches
- `setup/` — hub setup branches
- `code-documentation/` — the documentation pipeline's own output branches

Outside those reserved prefixes, keep each branch scoped to one logical change, matching the "single logical change per PR" rule below.

### Opening a Pull Request

The pull request template (`.github/PULL_REQUEST_TEMPLATE.md`) is applied automatically when you open a PR. It asks you to confirm, before submitting:

- You have read `CONTRIBUTING.md` at the repository root.
- The code is formatted — the `format_check` target passes (or you ran `format` and re-committed the result).
- The PR contains a single logical change.
- The PR contains tests for the change.
- The PR description explains the change in detail.
- Any related work is linked in the description.

### Automated Checks on a Pull Request

Once opened, a pull request against `master` runs:

- **OSQuery Test** — builds the macOS (x86-64 and ARM64) and Windows clients, runs the release-schema exporter's unit tests (`schema_test`), and verifies the built table schema against each platform binary. An `all-checks` job aggregates the matrix and fails the PR if any leg fails or is cancelled.
- **Flamingo Code Review** — reviews the diff against the active rule catalog (the same conventions summarized below). Review is requested on demand (adding the `flamingo-review` label, posting a `@flamingo-review` comment, or checking the box in the bot's invitation comment); a `flamingo-review-always` label subscribes a PR to review on every push instead.
- **Flamingo Code Documentation** — re-indexes the code graph on every push to the default branch; it does not run on documentation-only changes.

### Review

A PR is expected to be reviewed by a committer before merge, per the note embedded in the pull request template. CODEOWNERS for this fork are defined in `.github/CODEOWNERS`, which supersedes the upstream `CODEOWNERS` at the repository root for `.github/` paths, routing `.github/`, `.github/workflows`, and the `CODEOWNERS` file itself to the appropriate reviewing team. The root `CODEOWNERS` file inherited from upstream osquery still assigns general write access elsewhere in the tree.

### Commit Messages

Keep each commit scoped to the single logical change the PR template requires — do not mix an unrelated formatting pass with a functional change in the same commit. Write commit summaries as a concise, imperative description of what changed. If a commit is a formatting-only correction produced by the `format` target, say so in the message so reviewers can skip re-reading whitespace-only diffs, and keep it separate from the commit containing the logical change. Match the same tone the review checklist asks for in `Status` and `LOG(N)` text: avoid punctuation-heavy or contraction-heavy prose.

---

## Code Style and Conventions

osquery is a C++/CMake/Python/Bash codebase. The conventions below are enforced by this repository's active automated code review on every pull request; treat them as requirements, not suggestions.

### File Headers and Namespacing

Every production `.cpp` and `.h` file must begin with the canonical osquery copyright and SPDX header:

```cpp
/**
 * Copyright (c) 2014-present, The osquery authors
 *
 * This source code is licensed as defined by the LICENSE file found in the
 * root directory of this source tree.
 *
 * SPDX-License-Identifier: (Apache-2.0 OR GPL-2.0-only)
 */
```

All definitions under `osquery/`, `plugins/`, `external/`, and `openframe/` must be wrapped in `namespace osquery { ... }`. This applies equally to the `openframe/` integration files — they are part of the osquery codebase and follow the same structural rules as everything under `osquery/`.

### Error Handling

Fallible operations return `osquery::Status`, never a thrown exception:

```cpp
Status::success();
Status::failure("message describing the failure");
Status(1, "message describing the failure");
```

Callers check `.ok()` before proceeding. `std::runtime_error` and other exceptions are not the pattern this codebase uses outside of constructors with no other option, inside `osquery/`, `plugins/`, `external/`, and `openframe/` alike.

### Logging

All diagnostic output goes through the glog-style macros from `<osquery/logger/logger.h>`:

```cpp
LOG(INFO) << "descriptive message";
LOG(WARNING) << "descriptive message";
LOG(ERROR) << "descriptive message";
VLOG(1) << "verbose diagnostic detail";
```

`std::cout` and `std::cerr` are reserved for Python test utilities and CLI tooling, not for C++ production or plugin code. `Status` and `LOG(N)` messages should avoid punctuation and contractions.

### Flags

Command-line flags are declared with osquery's own macros, never raw gflags:

```cpp
FLAG(bool, example_flag, false, "Description of the flag");
CLI_FLAG(string, example_cli_flag, "default", "Startup-only flag description");
HIDDEN_FLAG(int32, example_hidden_flag, 0, "Undocumented flag description");
```

Flags declared in another translation unit are imported with `DECLARE_*` macros, and `FLAG_ALIAS` creates backward-compatible aliases. Raw `DEFINE_bool`/`DEFINE_string` from gflags must not appear in osquery source.

### Plugin Registration

Plugins self-register at file scope with `REGISTER_INTERNAL(ClassName, "registry-name", "plugin-name")` for core plugins, or `REGISTER_EXTERNAL(...)` for SDK extensions. Manual calls to registry APIs for self-registration are not used.

### Naming and Scope

- Named compile-time or file-scope constants use a leading `k` in `kPascalCase` style (for example `kMaxRecursiveGlobs`, `kDatabaseKeyPrefix`). ALL_CAPS macro-style names are not used for C++ constants.
- File-local constants and helper functions belong in an anonymous namespace (`namespace { ... }`) or are marked `static`, to avoid symbol leakage across translation units.

### Platform Guards

Platform-specific code uses `#ifdef WIN32` / `#ifndef WIN32` (not `_WIN32` or `__linux__`) as the canonical Windows guard. Code should compile cleanly across the three supported platforms.

### OpenFrame-Specific Behaviour

New OpenFrame integration behaviour is gated at runtime on `FLAGS_openframe_mode`, not on compile-time `#ifdef` guards, so the same binary can run in standard and OpenFrame modes without separate builds.

### Formatting

Before committing, verify formatting compliance:

1. Build the `format_check` target.
2. If it reports issues, move the affected files to the git staging area.
3. Build the `format` target to apply formatting.
4. Re-commit the reformatted files.

The pull request template requires this step to be completed before a PR is submitted. More detail on building these targets lives in [Local Development](./docs/development/setup/local-development.md).

### Review-Quality Expectations

Beyond the macro-level rules above, reviewers and the PR template specifically look for:

| Area | Expectation |
|---|---|
| Utilities | Reuse common utilities under `osquery/utils` instead of reinventing them |
| C++ style | Use modern C++ structures and idioms wherever possible |
| Resource safety | No memory or file-descriptor leaks; check every early return and destructor |
| Casting | No explicit C-style casts (for example `(int)my_var`); use `static_cast` |
| Includes | Include only what you use — minimal includes |
| Comments | Comments on methods, structures, and classes follow the existing patterns in the file |
| Status/log text | `Status` and `LOG(N)` messages avoid punctuation and contractions |
| Consistency | New code should look and feel like the surrounding codebase |

> **Known deviation to avoid copying:** some existing files under `openframe/` currently throw `std::runtime_error`, define classes outside `namespace osquery`, or omit the copyright header. These are flagged by the active review rules (`OSQUERY-001`, `OSQUERY-002`, `OSQUERY-002-2`, `OSQUERY-003`, `OSQUERY-010`) as non-conformant. Do not copy these patterns into new code — follow the conventions described above instead. See [Security](./docs/development/security/README.md) for more detail on this known gap.

For a map of the codebase's major components (core daemon, configuration, database layer, events, tables), see [Architecture Overview](./docs/development/architecture/README.md).

---

## Running and Writing Tests

Tests are colocated with the components they exercise rather than kept in a single top-level test directory — for example `osquery/core/tests/`, `osquery/config/tests/`, and `osquery/carver/tests/carver_tests.cpp`. Full detail, including how the GoogleTest suite, the Python integration tests under `tools/tests/`, and the release schema exporter's standalone unit tests are organized and run, is in [Testing](./docs/development/testing/README.md).

In short:

- Add a `tests/` subdirectory next to the code under test, naming new files `<topic>_tests.cpp`, following the existing per-module convention.
- New GoogleTest fixtures follow the pattern used throughout the test tree (`TEST_F` fixtures calling `platformSetup()`, `registryAndPluginInit()`, and `initDatabasePluginForTesting()`).
- Integration tests for virtual tables live under `tests/integration/tables/` and use a `ValidationMap` keyed by column name with type validators (`NonEmptyString`, `IntType`, `NormalType`, `FileOnDisk`, etc.), a query executed with `execute_query()`, and a call to `validate_rows(data, row_map)`.
- Every pull request is expected to contain tests for the change, per the PR template's explicit checklist item.
- CI enforces this structurally: the `schema_test`, `build_macos`, and `build_windows` jobs (rolled up by `all-checks`) must all pass, including the schema-verification step that runs real SELECTs against the built binary.

See [Testing](./docs/development/testing/README.md) for the exact build and run commands, and [Contributing Guidelines](./docs/development/contributing/guidelines.md) for how test expectations fit into the overall review checklist.

---

## Reporting Security Issues

Do not open a public GitHub issue, pull request, or Slack post for a security vulnerability. Report it following the process in [SECURITY.md](./SECURITY.md).

For guidance on the security-relevant surfaces of this codebase itself (OpenFrame authentication/token components, the database and storage abstractions, input handling in the SQL and table layers), see [Security](./docs/development/security/README.md).

---

## Where to Find More Documentation

The full documentation set for this repository starts at [docs/README.md](./docs/README.md). From there you can reach:

- [Development](./docs/development/README.md) — the entry point for environment setup, architecture, security, testing, and contributing.
- [Architecture Overview](./docs/development/architecture/README.md) — how the core daemon, configuration, database layer, events, and tables fit together.
- [Contributing Guidelines](./docs/development/contributing/guidelines.md) — the detailed version of the conventions summarized above.
- [Getting Started](./docs/getting-started/introduction.md), [Prerequisites](./docs/getting-started/prerequisites.md), [Quick Start](./docs/getting-started/quick-start.md), and [First Steps](./docs/getting-started/first-steps.md) — for anyone new to the project.

---

## Code of Conduct

Contributors are expected to follow the project's [Code of Conduct](./CODE_OF_CONDUCT.md). Be respectful, collaborative, and constructive in both Slack and code reviews.

---

<div align="center">
  Built with 💛 by the <a href="https://www.flamingo.run/about"><b>Flamingo</b></a> team
</div>
