# Osquery Documentation

Welcome to the documentation for `osquery` ([flamingo-stack/osquery](https://github.com/flamingo-stack/osquery)), a cross-platform system-observation engine that exposes operating-system state through SQL.

## 📚 Table of Contents

### Getting Started

- [Introduction](./getting-started/introduction.md) — `osquery` is a cross-platform system-observation engine that exposes operating-system state through SQL, instead of writing bespoke scripts to inspect processes, files, and other host state.
- [Prerequisites](./getting-started/prerequisites.md) — What you need installed, configured, and verified before you build or work with the `flamingo-stack/osquery` repository.
- [Quick Start](./getting-started/quick-start.md) — Verifying every C/C++ source file carries the required copyright header and getting a working build running quickly.
- [First Steps](./getting-started/first-steps.md) — What to do right after you have built or installed `osquery` from this repository, and how to configure it for first use.

### Development

- [Development Overview](./development/README.md) — Entry point for development workflow documentation.
- [Architecture Overview](./development/architecture/README.md) — `osquery` is a cross-platform system-observation engine that exposes operating-system state through SQL tables, scheduled queries, and event streams.
- [Contributing Guidelines](./development/contributing/guidelines.md) — How to propose a change to `flamingo-stack/osquery`, the code style the automated reviewer and maintainers expect, and how branches and reviews work.
- [Security](./development/security/README.md) — The security-relevant surfaces of the `osquery` repository, including OpenFrame authentication/token components and data handling.
- [Environment Setup](./development/setup/environment.md) — Preparing a local machine to build, run, and modify osquery, a C++ project with Python tooling.
- [Local Development](./development/setup/local-development.md) — How to clone, build, run, and debug osquery on your workstation.
- [Testing](./development/testing/README.md) — How osquery's C++/CMake-based test suite is organized and how to run it, with Python used for release tooling and integration scaffolding.

### Reference

Reference docs are in `./reference/architecture/`. Core modules include:

- [Repository Overview](./reference/architecture/README.md) - High-level description of osquery as a cross-platform system-observation engine exposing SQL tables, scheduled queries, event streams, and configuration plugins
- [Ecosystem](./reference/architecture/ecosystem.md) - How this repository fits the wider dependency graph
- [Osquery Core](./reference/architecture/osquery-core/osquery-core.md) - Process lifecycle, configuration flags, SQL table execution, scheduled-query result tracking, and logging contracts
  - [Lifecycle and Configuration](./reference/architecture/osquery-core/osquery-core/lifecycle/lifecycle.md) - Process startup, role selection, flags, platform setup, and shutdown coordination
  - [SQL Execution and Scheduled Results](./reference/architecture/osquery-core/osquery-core/sql_execution/sql_execution.md) - Connects SQLite virtual tables to osquery table plugins and tracks scheduled-query history
  - [Supervision and Logging](./reference/architecture/osquery-core/osquery-core/supervision-and-logging/supervision-and-logging.md) - Pluggable result/status logging plus worker and extension health enforcement
- [Osquery Core Windows](./reference/architecture/osquery-core-windows/osquery-core-windows.md) - Windows-specific runtime primitives
  - [Native API](./reference/architecture/osquery-core-windows/native_api.md) - Windows Native API data contracts and dynamically callable function signatures
  - [WMI Support](./reference/architecture/osquery-core-windows/wmi_support.md) - Windows Management Instrumentation helper types
- [Osquery Database](./reference/architecture/osquery-database/osquery-database.md) - Storage abstraction for configuration state, scheduled-query data, event state, logs, and carves
  - [Database Core](./reference/architecture/osquery-database/database_core.md) - Lexer-facing portion of the database area
  - [Database Core Overview](./reference/architecture/osquery-database/database_core_overview.md) - The `EphemeralDatabasePlugin`-adjacent database abstraction in `osquery/database/database.cpp`
  - [Ephemeral Storage](./reference/architecture/osquery-database/ephemeral_storage.md) - The `ephemeral_storage` child module
  - [Ephemeral Storage Overview](./reference/architecture/osquery-database/ephemeral_storage_overview.md) - The built-in `EphemeralDatabasePlugin` in `osquery/database/ephemeral.cpp`
- [Osquery Config](./reference/architecture/osquery-config/osquery-config.md) - Loads, validates, transforms, refreshes, and persists osquery configuration
- [Osquery SQL](./reference/architecture/osquery-sql/osquery-sql.md) - SQLite-backed execution layer turning SQL statements into typed query results
  - [SQLite Execution](./reference/architecture/osquery-sql/sqlite_execution/sqlite_execution.md) - SQLite connection abstraction, query execution path, and authorization policy
  - [Virtual Table Integration](./reference/architecture/osquery-sql/virtual_table_integration/virtual_table_integration.md) - Adapts osquery table plugins to SQLite's virtual-table API
- [Osquery Distributed](./reference/architecture/osquery-distributed/osquery-distributed.md) - Coordinates SQL work received from a remote distributed-query plugin
- [Osquery Devtools](./reference/architecture/osquery-devtools/osquery-devtools.md) - The interactive and scripted osquery shell
- [Osquery Events](./reference/architecture/osquery-events/osquery-events.md) - Common publish/subscribe runtime used by event-backed tables
- [Osquery Events Darwin](./reference/architecture/osquery-events-darwin/osquery-events-darwin.md) - macOS-specific event publishers and event-context models
- [Osquery Events Linux](./reference/architecture/osquery-events-linux/osquery-events-linux.md) - Linux event publishers for process, file, socket, security, hardware, and syslog activity
- [Osquery Events Windows](./reference/architecture/osquery-events-windows/osquery-events-windows.md) - Windows-native event collection
  - [Event Tracing for Windows (ETW)](./reference/architecture/osquery-events-windows/etw.md) - Windows ETW integration
  - [Windows Event Log](./reference/architecture/osquery-events-windows/event_log.md) - Native Windows Event Log subscriptions
  - [NTFS File Events](./reference/architecture/osquery-events-windows/ntfs.md) - Windows NTFS file-change monitoring via the USN Journal
- [Osquery Experimental Linuxevents](./reference/architecture/osquery-experimental-linuxevents/osquery-experimental-linuxevents.md) - Connects Linux process-event collection to the osquery table and service lifecycle
  - [BPF Process Events Table](./reference/architecture/osquery-experimental-linuxevents/bpf_process_events_table.md) - Core component for the BPF process events table
  - [Linux Events Service](./reference/architecture/osquery-experimental-linuxevents/linux_events_service.md) - Generated Augeas lexer component used in Linux event handling
  - [BPF Process Events Table (sub-module)](./reference/architecture/osquery-experimental-linuxevents/osquery-experimental-linuxevents/bpf_process_events_table/bpf_process_events_table.md) - Adapts Linux process-event batches to osquery's table-plugin interface
  - [Linux Events Service (sub-module)](./reference/architecture/osquery-experimental-linuxevents/osquery-experimental-linuxevents/linux_events_service/linux_events_service.md) - Lifecycle management of Linux event collection
- [Osquery Extensions](./reference/architecture/osquery-extensions/osquery-extensions.md) - Process-to-process extension API for adding registries and plugins
- [Osquery Filesystem](./reference/architecture/osquery-filesystem/osquery-filesystem.md) - Platform-neutral filesystem API
- [Osquery Hashing](./reference/architecture/osquery-hashing/osquery-hashing.md) - Common hashing primitives for MD5, SHA-1, and SHA-256 digests
- [Osquery Logger Benchmarks](./reference/architecture/osquery-logger-benchmarks/osquery-logger-benchmarks.md) - Measures the cost of status-log delivery and direct string logging
- [Osquery Main Benchmarks](./reference/architecture/osquery-main-benchmarks/osquery-main-benchmarks.md) - Executable entry point for osquery's main benchmark process
- [Osquery Numeric Monitoring](./reference/architecture/osquery-numeric-monitoring/osquery-numeric-monitoring.md) - Process-wide API for recording numeric telemetry points
- [Osquery Process Posix](./reference/architecture/osquery-process-posix/osquery-process-posix.md) - POSIX implementation of osquery's process lifecycle abstraction
- [Osquery Profiler Posix](./reference/architecture/osquery-profiler-posix/osquery-profiler-posix.md) - Scoped resource and wall-clock profiling for instrumented osquery code
- [Osquery Remote](./reference/architecture/osquery-remote/osquery-remote.md) - Reusable HTTP/HTTPS transport layer for communicating with remote services
- [Osquery SQL Benchmarks](./reference/architecture/osquery-sql-benchmarks/osquery-sql-benchmarks.md) - Measures the cost of executing SQL against osquery virtual tables
- [Osquery System Usersgroups Windows](./reference/architecture/osquery-system-usersgroups-windows/osquery-system-usersgroups-windows.md) - In-memory data model and indexed caches for Windows users and groups
- [Osquery Worker IPC Posix](./reference/architecture/osquery-worker-ipc-posix/osquery-worker-ipc-posix.md) - POSIX pipe-channel factory for table-oriented interprocess communication

**Table modules (`osquery-tables-*`):**

- [Applications: Chrome](./reference/architecture/osquery-tables-applications-chrome/osquery-tables-applications-chrome.md) - Discovery and normalization logic for Chrome-based browser inspection
- [Applications: Darwin](./reference/architecture/osquery-tables-applications-darwin/osquery-tables-applications-darwin.md) - macOS application and browser-extension inventory
- [Applications: JetBrains](./reference/architecture/osquery-tables-applications-jetbrains/osquery-tables-applications-jetbrains.md) - Inventories JetBrains IDE plugins per user
- [Applications: Posix](./reference/architecture/osquery-tables-applications-posix/osquery-tables-applications-posix.md) - Data contract for turning Prometheus scrape responses into osquery rows
- [Applications: VS Code](./reference/architecture/osquery-tables-applications-vscode/osquery-tables-applications-vscode.md) - Discovers Visual Studio Code and VS Code Insiders extensions
- [Events: Darwin](./reference/architecture/osquery-tables-events-darwin/osquery-tables-events-darwin.md) - macOS event streams as osquery event-table rows
  - [Hardware and User Interaction Events](./reference/architecture/osquery-tables-events-darwin/hardware_and_user_interaction_events.md) - macOS event subscribers for hardware changes and user interaction
  - [OpenBSM Process and Login Events](./reference/architecture/osquery-tables-events-darwin/openbsm_process_and_login_events.md) - Adapts macOS OpenBSM audit records into osquery rows
  - [OpenBSM Socket Events](./reference/architecture/osquery-tables-events-darwin/openbsm_socket_events.md) - Converts OpenBSM audit records for connect/bind/accept operations
  - [Storage and File Events](./reference/architecture/osquery-tables-events-darwin/storage_and_file_events.md) - Darwin event subscribers for disk, volume, and file-system activity
- [Events: Linux](./reference/architecture/osquery-tables-events-linux/osquery-tables-events-linux.md) - Adapts Linux kernel and userspace event publishers into osquery event subscribers
- [Events: Windows](./reference/architecture/osquery-tables-events-windows/osquery-tables-events-windows.md) - Adapts PowerShell script activity from the Windows Event Log
- [Networking: Curl](./reference/architecture/osquery-tables-networking-curl/osquery-tables-networking-curl.md) - TLS certificate inspection for network hosts
- [Networking: Darwin](./reference/architecture/osquery-tables-networking-darwin/osquery-tables-networking-darwin.md) - macOS-specific IPv6, routing, and ARP table generators
  - [Interface IPv6](./reference/architecture/osquery-tables-networking-darwin/interface_ipv6.md) - Darwin-specific IPv6 interface table
  - [Routes and ARP](./reference/architecture/osquery-tables-networking-darwin/routes_arp.md) - Kernel route entries and IPv4 neighbor mappings
  - [Interface IPv6 (sub-module)](./reference/architecture/osquery-tables-networking-darwin/osquery-tables-networking-darwin/interface_ipv6/interface_ipv6.md) - Enumerates interfaces through the shared POSIX helper
  - [Routes and ARP (sub-module)](./reference/architecture/osquery-tables-networking-darwin/osquery-tables-networking-darwin/routes_arp/routes_arp.md) - Adapts Darwin kernel route messages into osquery rows
- [Networking: Linux](./reference/architecture/osquery-tables-networking-linux/osquery-tables-networking-linux.md) - Linux-specific networking table support and low-level data adapters
- [Networking: Posix](./reference/architecture/osquery-tables-networking-posix/osquery-tables-networking-posix.md) - Portable networking-table primitives for POSIX platforms
  - [DNS Resolvers](./reference/architecture/osquery-tables-networking-posix/dns_resolvers.md) - POSIX `dns_resolvers` table generator
  - [Interfaces](./reference/architecture/osquery-tables-networking-posix/interfaces.md) - POSIX network-interface discovery
  - [Utils](./reference/architecture/osquery-tables-networking-posix/utils.md) - Platform-aware networking helpers
  - [DNS Resolvers (sub-module)](./reference/architecture/osquery-tables-networking-posix/dns_resolvers/dns_resolvers.md) - Reads default resolver state populated by libresolv
  - [Interfaces (sub-module)](./reference/architecture/osquery-tables-networking-posix/interfaces/interfaces.md) - Enumerates POSIX network interfaces
  - [Utilities (sub-module)](./reference/architecture/osquery-tables-networking-posix/utils/utils.md) - Normalizes native POSIX networking structures
- [Networking: Windows](./reference/architecture/osquery-tables-networking-windows/osquery-tables-networking-windows.md) - Exposes Windows Firewall rules
- [System: Darwin](./reference/architecture/osquery-tables-system-darwin/osquery-tables-system-darwin.md) - macOS-specific system tables
- [System: EFI](./reference/architecture/osquery-tables-system-efi/osquery-tables-system-efi.md) - Packed data structures for interpreting EFI device paths
- [System: Hash](./reference/architecture/osquery-tables-system-hash/osquery-tables-system-hash.md) - The `hash` virtual table implementation
- [System: Linux](./reference/architecture/osquery-tables-system-linux/osquery-tables-system-linux.md) - Linux-specific virtual tables exposing operating-system state
- [System: Posix](./reference/architecture/osquery-tables-system-posix/osquery-tables-system-posix.md) - Portable POSIX-oriented system tables and supporting utilities
  - [Certificate Utilities](./reference/architecture/osquery-tables-system-posix/certificate_utilities/certificate_utilities.md) - OpenSSL-backed helpers for extracting certificate metadata
  - [Resource Limits](./reference/architecture/osquery-tables-system-posix/resource_limits/resource_limits.md) - Implements `genUlimitInfo` reporting process resource limits
  - [Session Records](./reference/architecture/osquery-tables-system-posix/session_records/session_records.md) - Current-login and historical-login table generators
  - [Shell History](./reference/architecture/osquery-tables-system-posix/shell_history/shell_history.md) - Discovers shell history files for users
- [System: Python](./reference/architecture/osquery-tables-system-python/osquery-tables-system-python.md) - The `python_packages` system table
- [System: SMBIOS](./reference/architecture/osquery-tables-system-smbios/osquery-tables-system-smbios.md) - Shared data model and parsing helpers for SMBIOS information
- [System: Windows](./reference/architecture/osquery-tables-system-windows/osquery-tables-system-windows.md) - Windows-specific table generators for host inventory and security posture
- [Utility Tables](./reference/architecture/osquery-tables-utility/osquery-tables-utility.md) - The `file` and `time` host-inspection tables
  - [File Table](./reference/architecture/osquery-tables-utility/file_table.md) - Filesystem metadata and platform-specific link information
  - [Time Table](./reference/architecture/osquery-tables-utility/time_table.md) - Cross-platform `time` table generator
  - [File Table (sub-module)](./reference/architecture/osquery-tables-utility/osquery-tables-utility/file_table/file_table.md) - Resolves constrained paths and directories
  - [Time Table (sub-module)](./reference/architecture/osquery-tables-utility/osquery-tables-utility/time_table/time_table.md) - Samples the system clock and derives UTC calendar values
- [YARA Tables](./reference/architecture/osquery-tables-yara/osquery-tables-yara.md) - Connects YARA rule scanning to operating-system file-change events
  - [Posix Events](./reference/architecture/osquery-tables-yara/osquery-tables-yara/posix_events/posix_events.md) - YARA file monitoring for Linux and macOS
  - [Windows Events](./reference/architecture/osquery-tables-yara/osquery-tables-yara/windows_events/windows_events.md) - Integrates YARA scanning with osquery's NTFS event publisher

**Utility modules (`osquery-utils-*`):**

- [Caches](./reference/architecture/osquery-utils-caches/osquery-utils-caches.md) - Header-oriented LRU cache template
- [Conversions](./reference/architecture/osquery-utils-conversions/osquery-utils-conversions.md) - Platform-specific adapters for operating-system representations
- [Enum Class Hash](./reference/architecture/osquery-utils-enum-class-hash/osquery-utils-enum-class-hash.md) - Header-only hashing functor for C++ enumeration types
- [Linux DPKG](./reference/architecture/osquery-utils-linux-dpkg/osquery-utils-linux-dpkg.md) - Typed interface for reading installed Debian package metadata via `libdpkg`
- [Pidfile](./reference/architecture/osquery-utils-pidfile/osquery-utils-pidfile.md) - Abstraction for creating, locking, reading, writing, and removing PID files
- [System](./reference/architecture/osquery-utils-system/osquery-utils-system.md) - Portable operating-system helpers for host identity, time conversion, and uptime
- [Windows](./reference/architecture/osquery-utils-windows/osquery-utils-windows.md) - Parsers for Windows Shell Item data

**Plugins (`plugins-*`):**

- [Config](./reference/architecture/plugins-config/plugins-config.md) - Built-in configuration integration layer
- [Distributed](./reference/architecture/plugins-distributed/plugins-distributed.md) - TLS-backed distributed query plugin
- [Logger](./reference/architecture/plugins-logger/plugins-logger.md) - Filesystem-backed logger plugin

**CI and codegen tools (`tools-*`):**

- [GitHub API](./reference/architecture/tools-ci-cve/github_api.md) - HTTP client used by CVE tooling to read and create GitHub issues
- [Third Party Libraries CVEs Scanner](./reference/architecture/tools-ci-cve/third_party_libraries_cves_scanner.md) - Command-line Python utility checking third-party libraries for known vulnerabilities
- [Tools CI CVE](./reference/architecture/tools-ci-cve/tools-ci-cve.md) - Continuous-integration utility for CVE checks against the osquery manifest
- [Tools Codegen](./reference/architecture/tools-codegen/tools-codegen.md) - Python-based pipeline turning table specification files into generated outputs

**Bundled third-party dependency layers:**

- [Augeas Linux Aarch64](./reference/architecture/augeas-linux-aarch64/augeas-linux-aarch64.md) - Generated, architecture-specific Augeas language front end for Linux ARM64
- [Augeas Linux X86 64](./reference/architecture/augeas-linux-x86_64/augeas-linux-x86_64.md) - Generated Augeas language front end for Linux x86_64
- [Augeas macOS Aarch64](./reference/architecture/augeas-macos-aarch64/augeas-macos-aarch64.md) - Generated Augeas language front end for macOS ARM64
- [Augeas macOS X86 64](./reference/architecture/augeas-macos-x86_64/augeas-macos-x86_64.md) - Generated Augeas language front end for macOS Intel 64-bit
- [Augeas Gnulib Linux Aarch64](./reference/architecture/augeas-gnulib-linux-aarch64/augeas-gnulib-linux-aarch64.md) - Generated, architecture-specific Gnulib portability layer for Linux ARM64
- [Augeas Gnulib Linux X86 64](./reference/architecture/augeas-gnulib-linux-x86_64/augeas-gnulib-linux-x86_64.md) - Generated Gnulib portability layer for Linux x86_64
  - [Filesystem Metadata](./reference/architecture/augeas-gnulib-linux-x86_64/filesystem_metadata.md) - Generated `sys/stat.h` wrapper
  - [Locale and Stream I/O](./reference/architecture/augeas-gnulib-linux-x86_64/locale_and_stream_io.md) - Generated `locale.h` and `stdio.h` wrappers
  - [Standard Library and Platform Types](./reference/architecture/augeas-gnulib-linux-x86_64/standard_library_and_platform_types.md) - Generated `stdlib.h` and `sys/types.h` wrappers
  - [Time and Clock Interfaces](./reference/architecture/augeas-gnulib-linux-x86_64/time_and_clock_interfaces.md) - Generated `sys/time.h` and `time.h` wrappers
  - [Filesystem Metadata (sub-module)](./reference/architecture/augeas-gnulib-linux-x86_64/augeas-gnulib-linux-x86_64/filesystem_metadata/filesystem_metadata.md) - `stat` and `timespec` components
  - [Locale and Stream I/O (sub-module)](./reference/architecture/augeas-gnulib-linux-x86_64/augeas-gnulib-linux-x86_64/locale_and_stream_io/locale_and_stream_io.md) - `lconv` and `obstack` components
  - [Standard Library and Platform Types (sub-module)](./reference/architecture/augeas-gnulib-linux-x86_64/augeas-gnulib-linux-x86_64/standard_library_and_platform_types/standard_library_and_platform_types.md) - `random_data` and `rpl_ino_t` regions
  - [Time and Clock Interfaces (sub-module)](./reference/architecture/augeas-gnulib-linux-x86_64/augeas-gnulib-linux-x86_64/time_and_clock_interfaces/time_and_clock_interfaces.md) - `timeval`, `timespec`, `tm` components
- [Augeas Gnulib macOS Aarch64](./reference/architecture/augeas-gnulib-macos-aarch64/augeas-gnulib-macos-aarch64.md) - Generated Gnulib portability layer for macOS ARM64
- [Augeas Gnulib macOS X86 64](./reference/architecture/augeas-gnulib-macos-x86_64/augeas-gnulib-macos-x86_64.md) - Generated Gnulib portability layer for macOS x86_64
  - [Filesystem Metadata](./reference/architecture/augeas-gnulib-macos-x86_64/filesystem_metadata.md) - Filesystem metadata types and mode predicates
  - [Locale Stdio Stdlib](./reference/architecture/augeas-gnulib-macos-x86_64/locale_stdio_stdlib.md) - Locale, standard I/O, and standard-library compatibility headers
  - [Time Compatibility](./reference/architecture/augeas-gnulib-macos-x86_64/time_compatibility.md) - Portable time-header layer normalizing system time declarations
  - [Filesystem Metadata (sub-module)](./reference/architecture/augeas-gnulib-macos-x86_64/filesystem_metadata/filesystem_metadata.md) - Generated filesystem portability headers
  - [Locale Stdio Stdlib (sub-module)](./reference/architecture/augeas-gnulib-macos-x86_64/locale_stdio_stdlib/locale_stdio_stdlib.md) - Generated locale and I/O compatibility headers
  - [Time Compatibility (sub-module)](./reference/architecture/augeas-gnulib-macos-x86_64/time_compatibility/time_compatibility.md) - Generated time compatibility headers
- [Gflags](./reference/architecture/gflags/gflags.md) - Platform-generated command-line flag subsystem
- [Glog](./reference/architecture/glog/glog.md) - Bundled, cross-platform Google Logging interface
- [Libaudit](./reference/architecture/libaudit/libaudit.md) - Generated lookup-table declarations for the bundled audit-library integration
- [Libdevmapper Config](./reference/architecture/libdevmapper-config/libdevmapper-config.md) - Configuration model and access API for the bundled libdevmapper/LVM2 layer
- [Libgcrypt Aarch64](./reference/architecture/libgcrypt-aarch64/libgcrypt-aarch64.md) - Generated Libgcrypt 1.8.1 public interface for the Aarch64 build
- [Libgcrypt X86 64](./reference/architecture/libgcrypt-x86_64/libgcrypt-x86_64.md) - Generated Libgcrypt 1.8.1 public interface for the x86_64 build
- [Libmagic](./reference/architecture/libmagic/libmagic.md) - C interface for inspecting files via magic-number and content-based rules
- [Util Linux Blkid Aarch64](./reference/architecture/util-linux-blkid-aarch64/util-linux-blkid-aarch64.md) - AArch64 public interface for `libblkid`
- [Util Linux Blkid X86 64](./reference/architecture/util-linux-blkid-x86_64/util-linux-blkid-x86_64.md) - x86_64 generated interface for `libblkid`

### Diagrams

Visual documentation - View Mermaid diagrams in: `./diagrams/architecture/`

## 📖 Quick Links

- [Project README](../README.md) - Main project README
- [Contributing](../CONTRIBUTING.md) - How to contribute
- [License](../LICENSE.md) - License information

---
*Documentation generated by [🦩 flamingo Code Documentation](https://flamingo.run)*
