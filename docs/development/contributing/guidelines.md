# Contributing Guidelines

This document describes how to propose a change to `flamingo-stack/osquery`: the code style the automated reviewer and the maintainers expect, how branches and pull requests are structured, the commit message convention, and the checklist a change should pass before it is marked ready for review.

This repository has no GitHub Issues or GitHub Discussions workflow. Discussion about a change, a feature idea, or a question about the codebase belongs on the OpenMSP Slack community (https://www.openmsp.ai/, invite: https://join.slack.com/t/openmsp/shared_invite/zt-36bl7mx0h-3~U2nFH6nqHqoTPXMaHEHA), not in an issue tracker. Pull requests on `https://github.com/flamingo-stack/osquery/pulls` are the единственный place a change is tracked once work starts.

> For environment setup and local builds, see `../setup/environment.md` and `../setup/local-development.md`. For how the codebase is organized, see `../architecture/README.md`.

## Before You Start

- Read `CONTRIBUTING.md` at the repository root before opening a pull request — it is referenced directly from the pull request template (`.github/PULL_REQUEST_TEMPLATE.md`).
- Confirm the code builds with the `format_check` target before committing, and if it fails, regenerate with the `format` target and re-commit the changed files (see "Code Style and Conventions" below).
- Keep each pull request to a single logical change with its own tests. The PR template explicitly asks for this.

## Code Style and Conventions

osquery is a C++/CMake/Python/Bash codebase. The conventions below are enforced by the organization's automated code review on every pull request; treat them as requirements, not suggestions.

### C++ File Headers and Namespacing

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

All definitions under `osquery/`, `plugins/`, `external/`, and `openframe/` must be wrapped in `namespace osquery { ... }`. This applies equally to the `openframe/` integration files (for example `openframe/openframe_authorization_manager.cpp`, `openframe/openframe_encryption_service.cpp`) — they are part of the osquery codebase and follow the same structural rules as everything under `osquery/`.

### Error Handling

Fallible operations return `osquery::Status`, never a thrown exception. Use:

```cpp
Status::success();
Status::failure("message describing the failure");
Status(1, "message describing the failure");
```

Callers check `.ok()` before proceeding. `std::runtime_error` and other exceptions are not the pattern this codebase uses outside of constructors with no other option — this applies inside `osquery/`, `plugins/`, `external/`, and `openframe/` alike.

### Logging

All diagnostic output goes through the glog-style macros from `<osquery/logger/logger.h>`:

```cpp
LOG(INFO) << "descriptive message";
LOG(WARNING) << "descriptive message";
LOG(ERROR) << "descriptive message";
VLOG(1) << "verbose diagnostic detail";
```

`std::cout` and `std::cerr` are reserved for Python test utilities and CLI tooling, not for C++ production or plugin code. Per the PR template's review checklist, `Status` and `LOG(N)` messages should avoid punctuation and contractions.

### Flags

Command-line flags are declared with osquery's own macros, never raw gflags:

```cpp
FLAG(bool, example_flag, false, "Description of the flag");
CLI_FLAG(string, example_cli_flag, "default", "Startup-only flag description");
HIDDEN_FLAG(int32, example_hidden_flag, 0, "Undocumented flag description");
```

Flags declared in another translation unit are imported with `DECLARE_*` macros, and `FLAG_ALIAS` creates backward-compatible aliases. Raw `DEFINE_bool`/`DEFINE_string` from gflags must not appear in osquery source.

### Plugin Registration

Plugins self-register at file scope with `REGISTER_INTERNAL(ClassName, "registry-name", "plugin-name")` for core plugins, or `REGISTER_EXTERNAL(...)` for SDK extensions. Manual calls to registry APIs for self-registration are not used. The `osquery-database` component follows this pattern for its `rocksdb` and `ephemeral` plugins — see `../../reference/architecture/osquery-database/database_core_overview.md` and `../../reference/architecture/osquery-database/ephemeral_storage_overview.md` for how the database registry dispatches to an active `DatabasePlugin`.

### Naming and Scope

- Named compile-time or file-scope constants use a leading `k` in `kPascalCase` style (for example `kMaxRecursiveGlobs`, `kDatabaseKeyPrefix`). ALL_CAPS macro-style names are not used for C++ constants.
- File-local constants and helper functions belong in an anonymous namespace (`namespace { ... }`) or are marked `static`, to avoid symbol leakage across translation units.

### Platform Guards

Platform-specific code uses `#ifdef WIN32` / `#ifndef WIN32` (not `_WIN32` or `__linux__`) as the canonical Windows guard. Code should compile cleanly across the three supported platforms. Integration tests follow the same pattern, adding platform-specific validations inside `#ifdef WIN32` and `#ifdef __APPLE__` blocks rather than branching the shared test body.

### OpenFrame-Specific Behaviour

New OpenFrame integration behaviour is gated at runtime on `FLAGS_openframe_mode`, not on compile-time `#ifdef` guards. This lets the same binary run in standard and OpenFrame modes without separate builds.

### Table Integration Tests

Integration tests for virtual tables live under `tests/integration/tables/` and follow the existing pattern: a `ValidationMap` keyed by column name with type validators (`NonEmptyString`, `IntType`, `NormalType`, `FileOnDisk`, etc.), a query executed with `execute_query()`, and a call to `validate_rows(data, row_map)`. Tests are `TEST_F` fixtures that call `setUpEnvironment()` in `SetUp()`.

### Formatting

Before committing, verify formatting compliance:

1. Build the `format_check` target.
2. If it reports issues, move the affected files to the git staging area.
3. Build the `format` target to apply formatting.
4. Re-commit the reformatted files.

The pull request template requires this step to be completed before a PR is submitted. More detail on building these targets lives in `../setup/local-development.md`.

### Code Review Quality Bar

The following are the things the PR template and the automated reviewer specifically look for, beyond the macro-level rules above:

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

## Branch Naming and PR Process

### Target Branch

Pull requests target `master`. Both `.github/workflows/test.yml` and `.github/workflows/release.yml` are wired to `master`: `test.yml` runs on every pull request against `master`, and `release.yml` runs on pushes to `master` (plus a manual `workflow_dispatch` for tagging a release).

### Branch Prefixes Reserved by Automation

A few branch-name prefixes are reserved by the repository's own automation and should not be reused for manual feature branches, since the code-graph and documentation workflows treat them specially:

- `ai-fix/` — automated fix branches
- `setup/` — hub setup branches
- `code-documentation/` — the documentation pipeline's own output branches (`DOCS_BRANCH_PREFIX`)

Outside of those reserved prefixes, choose a branch name that describes the change concisely (for example a short, hyphenated description of the fix or feature). Keep branches scoped to one logical change, matching the "single logical change per PR" rule below.

### Opening a Pull Request

The pull request template at `.github/PULL_REQUEST_TEMPLATE.md` is applied automatically when you open a PR. It asks you to confirm, before submitting:

- [ ] You have read `CONTRIBUTING.md` at the repository root.
- [ ] The code is formatted — the `format_check` target passes (or you ran `format` and re-committed).
- [ ] The PR contains a single logical change.
- [ ] The PR contains tests for the change.
- [ ] The PR description explains the change in detail.
- [ ] Any related work is linked in the description.

### Automated Checks on a Pull Request

Once opened, a pull request against `master` runs:

- **OSQuery Test** (`.github/workflows/test.yml`) — builds the macOS (x86-64 and ARM64) and Windows clients, runs the release-schema exporter's unit tests (`schema_test`), and verifies the built table schema against each platform binary. The job named `all-checks` aggregates the matrix and fails the PR if any leg fails or is cancelled.
- **Flamingo Code Review** (`.github/workflows/flamingo-code-review.yml`) — reviews the diff against the active rule catalog (the same rules summarized in this document). Review is requested on demand: adding the `flamingo-review` label, posting a `@flamingo-review` comment, or checking the box in the bot's invitation comment. A `flamingo-review-always` label subscribes a specific PR to review on every push instead of once per request.
- **Flamingo Code Documentation** (`.github/workflows/code-documentation.yml`) — re-indexes the code graph on every push to the default branch; it does not run on documentation-only changes (`docs/**`, `**.md` are excluded from its push trigger).

A merge into `master` on a push (not a manual dispatch) triggers `OSQuery Release`, which builds macOS and Windows clients, exports and aggregates the versioned table schema, and publishes a prerelease build tagged `latest`. Because of this, a push to `master` is a release event — keep that in mind when deciding whether a change is ready to land.

### Review

CODEOWNERS for this fork are defined in `.github/CODEOWNERS`, which supersedes the upstream `CODEOWNERS` at the repository root for `.github/` paths:

```text
/.github/                  @flamingo-stack/devops-engineers
/.github/CODEOWNERS        @flamingo-stack/devops-engineers
```

The root `CODEOWNERS` file (inherited from upstream osquery) still assigns general write access to `@osquery/osquery-committers` and `@osquery/technical-steering-committee`, and restricts `.github/workflows` and the `CODEOWNERS` file itself to the upstream build-warden and steering-committee teams. A PR touching those paths in this fork is routed per `.github/CODEOWNERS` to `@flamingo-stack/devops-engineers`.

A PR is expected to be reviewed by a committer before merge, per the note embedded in the pull request template.

## Commit Message Format

This repository does not define a bespoke commit-message template of its own in the material reviewed for this guide; follow the conventions already visible in the codebase's history and the discipline the PR template asks for:

- Keep each commit scoped to the single logical change the PR template requires — do not mix an unrelated formatting pass with a functional change in the same commit.
- Write the commit summary as a concise, imperative description of what changed (for example "Fix range validation in ephemeral database scan", not "Fixed a bug" or "Update file").
- If a commit is a formatting-only correction produced by the `format` target, say so in the message so reviewers can skip re-reading whitespace-only diffs.
- Avoid punctuation-heavy or contraction-heavy prose in commit messages, matching the same tone the review checklist asks for in `Status` and `LOG(N)` text.

> Before pushing, run the `format_check` target (see "Formatting" above). A commit that only reformats files produced by `format` should be kept separate from the commit containing the logical change.

## Review Checklist

Use this checklist before marking a pull request ready for review, combining the PR template's own checklist with the active automated-review rules for this repository.

### Structural Checklist (from the PR template)

- [ ] `CONTRIBUTING.md` at the repository root has been read.
- [ ] `format_check` passes (or `format` was run and the result committed).
- [ ] The PR is a single logical change.
- [ ] Tests exist for the change.
- [ ] The description explains the change in detail.
- [ ] Related work is linked.

### C++ Convention Checklist

- [ ] New `.cpp`/`.h` files carry the standard copyright and SPDX header.
- [ ] All new definitions under `osquery/`, `plugins/`, `external/`, or `openframe/` are inside `namespace osquery`.
- [ ] Fallible functions return `Status`, not an exception.
- [ ] `Status::failure()` / `Status(code, message)` text has no trailing punctuation or contractions.
- [ ] New diagnostics use `LOG(...)` or `VLOG(n)`, never `std::cout`/`std::cerr`.
- [ ] New plugins register with `REGISTER_INTERNAL` or `REGISTER_EXTERNAL` at file scope.
- [ ] New flags use `FLAG` / `CLI_FLAG` / `HIDDEN_FLAG`, never raw gflags `DEFINE_*`.
- [ ] New constants use `kPascalCase`, not `ALL_CAPS`.
- [ ] File-local helpers and constants sit in an anonymous namespace or are `static`.
- [ ] Platform branches use `#ifdef WIN32` / `#ifndef WIN32`, and the change compiles on all supported platforms.
- [ ] New OpenFrame behaviour is gated on `FLAGS_openframe_mode` at runtime, not a compile-time `#ifdef`.

### Review-Quality Checklist (from the PR template's reviewer notes)

- [ ] Common utilities in `osquery/utils` are reused rather than reinvented.
- [ ] Modern C++ idioms are used where applicable.
- [ ] No memory or file-descriptor leaks on any early-return path or in any destructor.
- [ ] No explicit C-style casts; `static_cast` is used instead.
- [ ] Only the headers actually used are included.
- [ ] Comments on methods, structures, and classes follow the file's existing pattern.
- [ ] New table code that needs an integration test places it under `tests/integration/tables/` using `ValidationMap` and `validate_rows()`.
- [ ] The change reads consistently with the surrounding codebase.

### Process Checklist

- [ ] The branch does not reuse a reserved automation prefix (`ai-fix/`, `setup/`, `code-documentation/`).
- [ ] The PR targets `master`.
- [ ] CI (`OSQuery Test`) is green, including the `schema_test`, `build_macos`, and `build_windows` jobs rolled up by `all-checks`.
- [ ] Any CODEOWNERS-restricted path (`.github/`, `.github/workflows`, `CODEOWNERS`) has the appropriate team's review.
- [ ] Questions or design discussion were raised on the OpenMSP Slack community, not in a new GitHub issue (this repository does not use GitHub Issues or Discussions).

For environment and build setup needed to exercise these checks locally, see `../setup/environment.md` and `../setup/local-development.md`. For a map of the codebase's major components (database core, config, events, tables), see `../architecture/README.md` and the component-level references such as `../../reference/architecture/osquery-database/database_core.md` and `../../reference/architecture/osquery-database/ephemeral_storage.md`.
