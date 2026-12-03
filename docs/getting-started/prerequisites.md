# Prerequisites

This page lists what you need installed, configured, and verified before you build or work with the `flamingo-stack/osquery` repository. osquery is a C++ (cpp), Python, and shell project built with CMake; it compiles a large tree of vendored third-party libraries (augeas, gflags, glog, libgcrypt, librdkafka, RocksDB, Thrift, sleuthkit, and more, visible under `libraries/cmake/source/`) alongside the core `osquery/` daemon, shell, and table code.

> **Note:** Per repository ecosystem data (`get_repo_ecosystem`), this repository publishes no artifact consumed by other repositories in the graph, and coverage is partial — so this document focuses purely on what is needed to build and run osquery itself, not on any cross-repository integration.

## Required Software And Versions

osquery is built from source with CMake and a toolchain-driven build. The exact toolchain and CMake versions used by continuous integration are defined inside the repository's build configuration; the table below lists the baseline tooling categories a contributor needs before invoking a build.

| Tool / Component | Purpose | Where It Is Used |
|---|---|---|
| Git | Clone the repository and its submodules | Initial checkout |
| CMake | Primary build system generator for osquery and vendored libraries | Root build, `libraries/cmake/` |
| C/C++ toolchain (clang or gcc, platform-dependent) | Compiles `osquery/`, `plugins/`, `external/examples/`, and vendored libraries | Core build |
| Docker with `buildx` | Builds the `osquery/builder` multi-platform toolchain image | `tools/ci/Makefile`, `tools/ci/osquery-ubuntu20.04-toolchain.dockerfile` |
| Python 3 | Runs CI helper scripts (copyright header checks, CVE scanning) | `tools/ci/scripts/check_copyright_headers.py`, `tools/ci/scripts/cve/` |
| `nvdlib` (Python package, version 0.7.6) | NVD CVE lookups for the third-party library scanner | `tools/ci/scripts/cve/requirements.txt` |
| `pygit2` (Python package, version 1.13.3) | Git repository inspection for the CVE scanner tooling | `tools/ci/scripts/cve/requirements.txt` |

> **Note:** No `package.json` or Maven `pom.xml` exists in this repository (confirmed by repository facts) — osquery is not a Node.js or JVM project. Do not look for npm or Maven tooling here.

### Python Tooling For CI Scripts

If you intend to run the CVE-scanning tooling locally, install the pinned Python dependencies from `tools/ci/scripts/cve/requirements.txt`:

```bash
python3 -m pip install -r tools/ci/scripts/cve/requirements.txt
```

### Docker Toolchain Image

The `tools/ci/Makefile` defines targets that build the `osquery/builder` Docker image used for cross-platform compilation (`linux/amd64` and `linux/arm64`) via `osquery-ubuntu20.04-toolchain.dockerfile`. This requires Docker with the `buildx` plugin enabled:

```bash
docker buildx version
```

## System Requirements

osquery compiles a very large C++ codebase plus numerous vendored libraries (augeas, RocksDB, Thrift, libgcrypt, librpm, sleuthkit, aws-sdk-cpp, and more under `libraries/cmake/source/`), which is CPU- and memory-intensive.

| Resource | Minimum | Recommended |
|---|---|---|
| RAM | 24 GB | 32 GB |
| CPU Cores | 6 | 12 |
| Disk Space | 50 GB | 100 GB |

> **Warning:** Building the full dependency tree (vendored libraries plus the osquery core, tables, and tests) can exhaust memory on under-provisioned machines, causing the compiler or linker to be killed mid-build. Favor the recommended specification when building with the default parallelism settings.

### Supported Platforms

Based on the repository layout, osquery is built and tested across these target platform/architecture pairs, reflected throughout `libraries/cmake/source/*/config/` and `libraries/cmake/source/*/generated/`:

- Linux (`x86_64`, `aarch64`)
- macOS (`x86_64`, `aarch64`)
- Windows (`x86_64`, `aarch64`), for Windows-specific subsystems such as ETW, ETW/WMI support, ntfs and Event Log event tables (see `docs/reference/architecture/osquery-core-windows/` and `docs/reference/architecture/osquery-events-windows/`)

Which platform you build on determines which generated config headers and gnulib shims under `libraries/cmake/source/` are relevant (for example `libraries/cmake/source/augeas/generated/linux/x86_64/config/config.h` versus the `macos/aarch64` or `windows/x86_64` equivalents).

## Account / Access Requirements

- **GitHub access** to `https://github.com/flamingo-stack/osquery` for cloning, branching, and opening pull requests. This project does not use GitHub Issues or GitHub Discussions.
- **OpenMSP Slack community** for questions, support, and coordination instead of GitHub Issues/Discussions: join at `https://www.openmsp.ai/` or via the invite link `https://join.slack.com/t/openmsp/shared_invite/zt-36bl7mx0h-3~U2nFH6nqHqoTPXMaHEHA`.
- **Docker registry access** is only required if you intend to push the `osquery/builder` toolchain image (the `push` target in `tools/ci/Makefile`); building and loading locally with the `arm` or `x86` targets does not require registry credentials.
- **NVD API access** (optional): the CVE scanner in `tools/ci/scripts/cve/` depends on `nvdlib`, which talks to the National Vulnerability Database. Refer to your environment configuration for any API key requirements before running it.

## Environment Variables

osquery's runtime and build tooling rely on a small number of environment-influenced paths and flags. The table below reflects variables and CLI flags visible in the inlined source and documentation.

| Variable / Flag | Context | Notes |
|---|---|---|
| `OSQUERY_HOME` | Runtime default-path base | The `config_path` flag in the filesystem configuration plugin defaults to `osquery.conf` below `OSQUERY_HOME` (see `docs/reference/architecture/plugins-config/plugins-config.md`) |
| `config_path` (CLI flag, not an environment variable) | osquery daemon/shell configuration file location | Normalized per host platform by `FilesystemConfigPlugin` |
| `database_path` / `db_path` | Controls disk-backed RocksDB storage location | See `docs/reference/architecture/osquery-database/database_core_overview.md` |
| `disable_database` | Selects the in-memory `ephemeral` database plugin instead of persistent storage | Useful for local testing without a RocksDB-backed store |

> **Note:** Most of osquery's configuration surface is exposed through CLI/gflags-style flags (for example `config_plugin`, `config_check`, `config_refresh`) rather than process environment variables. Treat the table above as the starting set; consult `osquery/core/flags.cpp` and `osquery/core/flags.h` locally for the full flag list before assuming a setting is environment-variable driven.

For Docker-based image builds, no additional environment variables are required beyond a working `docker buildx` installation; the `push` target in `tools/ci/Makefile` derives its image tag directly from `git rev-parse --short HEAD`.

## Verification Commands

Run these checks before attempting a build or contributing a change.

```bash
# Confirm Git is available
git --version

# Confirm CMake is available
cmake --version

# Confirm a C/C++ compiler is available
cc --version
c++ --version

# Confirm Python 3 is available
python3 --version

# Confirm Docker and buildx are available (needed for the toolchain image)
docker --version
docker buildx version

# Confirm the CVE-scanner Python dependencies installed correctly
python3 -m pip show nvdlib pygit2
```

### Repository Sanity Checks

The copyright-header checker in `tools/ci/scripts/check_copyright_headers.py` expects to be run from the repository root, and validates that `.clang-format` and `LICENSE` exist there — a convenient way to confirm you are positioned correctly in a checkout:

```bash
# Run from the repository root; it exits 1 if required files are missing
# or if any source file lacks the required copyright header
python3 tools/ci/scripts/check_copyright_headers.py
```

### Docker Toolchain Image Build (Optional)

If you need the containerized build environment rather than a local toolchain, verify you can build a single-platform image locally:

```bash
# From tools/ci/
make x86   # builds and loads osquerybuilder:x86 locally (linux/amd64)
make arm   # builds and loads osquerybuilder:arm locally (linux/arm64)
```

## Platform-Specific Notes

### Windows

A prebuilt CLI download is available for Windows AMD64:

```text
https://github.com/flamingo-stack/openframe-cli/releases/latest/download/openframe-cli_windows_amd64.zip
```

Run the installer the same way as on other operating systems.

## Next Steps

Once the required tooling, system resources, and access described above are in place, continue to the introduction for an overview of the project, or proceed directly to the quick-start guide to begin building.
