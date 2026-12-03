# Osquery Tables System Windows

The Osquery Tables System Windows module provides Windows-specific table generators for host inventory, security posture, execution evidence, process inspection, software state, operating-system diagnostics, and crash analysis. The implementation is contained under `osquery/tables/system/windows` and exposes data through osquery's table framework as `QueryData`, `TableRows`, or yielded dynamic rows.

The module is Windows-only. Its implementations combine native Win32 and NT APIs, the Windows registry, COM interfaces, Windows Security Center, Windows Search, Windows Update, certificate stores, file formats, and selected dynamically loaded system DLLs.

## Scope And Responsibilities

The module covers the following functional areas:

- **Host and platform state:** DNS cache, Intel Management Engine firmware, kernel virtual-address shadowing, speculative-execution mitigations, and Windows security products.
- **Execution and persistence evidence:** AppCompat shims, Shimcache, Prefetch files, process state, and process memory mappings.
- **Trust and cryptography:** Authenticode signatures and certificate-store enumeration.
- **Operating-system management:** Registry access, Windows Search, Windows Update history, and WinGet package state.
- **Diagnostics:** Windows crash dumps and debugger-derived process information.
- **Shared Windows support:** Registry traversal, Windows string and time conversions, native handle lifetime management, and scoped COM or API resources.

## Architecture Overview

```mermaid
flowchart TD
    Query["SQL Query"] --> Context["QueryContext Constraints"]
    Context --> Generators["Windows Table Generators"]

    subgraph evidence["Execution And Host Evidence"]
        Generators --> Processes["Processes And Memory Maps"]
        Generators --> Prefetch["Prefetch Files"]
        Generators --> Shimcache["Shimcache And AppCompat Shims"]
        Generators --> Dns["DNS Cache"]
    end

    subgraph trust["Trust And Security"]
        Generators --> Authenticode["Authenticode"]
        Generators --> Certificates["Certificate Stores"]
        Generators --> Security["Security Products"]
        Generators --> Mitigations["KVA And Speculative Controls"]
    end

    subgraph management["Windows Management Data"]
        Generators --> Registry["Registry"]
        Generators --> Search["Windows Search"]
        Generators --> Updates["Windows Update History"]
        Generators --> Winget["WinGet Packages"]
    end

    subgraph diagnostics["Diagnostics And Hardware"]
        Generators --> Crashes["Windows Crashes"]
        Generators --> IntelME["Intel Management Engine"]
    end

    Registry --> Rows["Rows And QueryData"]
    Processes --> Rows
    Prefetch --> Rows
    Authenticode --> Rows
    Search --> Rows
    Updates --> Rows
    Rows --> SQLite["osquery SQLite Result"]
```

## Query And Resource Flow

Most generators receive a `QueryContext`, inspect constraints, call a Windows subsystem, normalize native values, and emit rows. Expensive operations are commonly conditional on selected columns or narrowed by equality and `LIKE` constraints.

```mermaid
sequenceDiagram
    participant Client as "SQL Client"
    participant Table as "Table Generator"
    participant Native as "Windows API Or File Store"
    participant Convert as "Normalization Helpers"

    Client->>Table: Submit constrained query
    Table->>Table: Inspect QueryContext
    Table->>Native: Enumerate or query Windows state
    Native-->>Table: Native structures, handles, or records
    Table->>Convert: Convert strings, timestamps, flags, and identifiers
    Convert-->>Table: Osquery-compatible values
    Table-->>Client: Return rows
```

## Component Organization

The core implementations are organized by source file rather than by a single shared service. The following sections describe each file's role and the important data path.

### AppCompat Shims

Source: [`osquery/tables/system/windows/appcompat_shims.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/appcompat_shims.cpp)

The `sdb` structure represents an installed Application Compatibility Database, commonly called an SDB. `genShims` performs a two-stage registry join:

1. It reads installed SDB metadata from `HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\InstalledSDB`.
2. It reads executable-specific entries from the `...\AppCompatFlags\Custom` key.
3. It derives an SDB identifier from the custom subkey name and joins it with the installed SDB metadata.
4. It emits the executable, SDB path, description, installation time, type, and SDB identifier.

The Windows timestamp stored in `DatabaseInstallTimeStamp` is converted from 100-nanosecond Windows epoch units to Unix time. The implementation depends on the shared Registry table's `queryKey` helper.

### Authenticode

Source: [`osquery/tables/system/windows/authenticode.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/authenticode.cpp)

Authenticode verifies a file's trust state and extracts signer certificate details. `SignatureInformation` is the normalized intermediate model, while `CustomUniquePtr` supplies RAII cleanup for certificate stores, certificate contexts, and cryptographic messages.

The flow is:

1. Require a `path` equality constraint, expanding path patterns when appropriate.
2. Open the file and check whether its hash is covered by a catalog signature.
3. Verify the embedded or catalog signature with `WinVerifyTrust`, including whole-chain revocation checks and no user interface.
4. Classify the result as `valid`, `trusted`, `invalid`, `missing`, `distrusted`, or `untrusted`.
5. For signed files, extract the original program name, serial number, issuer, and subject.

The generated row contains `path`, `original_program_name`, `serial_number`, `issuer_name`, `subject_name`, and `result`. Signature verification can fail because a file is inaccessible, malformed, unsigned, or unsupported by the local trust provider.

### Certificate Stores

Source: [`osquery/tables/system/windows/certificates.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/certificates.cpp)

The certificate implementation enumerates Windows system certificate stores and emits normalized certificate metadata. `_ENUM_ARG` carries callback state across the Windows certificate-store enumeration APIs, and `Header` describes the proprietary on-disk certificate record used for user Personal stores.

The implementation handles several store scopes:

- Current user stores.
- User stores associated with local SIDs.
- Service stores, translating service accounts to SIDs where possible.
- Personal certificate files under user profiles when registry enumeration does not expose them.

Rows include store identity and location, SID and username, SHA-1 fingerprint, common name, subject, issuer, self-signed status, validity interval, signing and key algorithms, key usage, key strength, subject key identifier, authority key identifier, serial number, and a display path. Certificate times are converted to Unix timestamps. The `ca` field is currently emitted as an unknown value because the implementation documents a pending CA-detection enhancement.

### DNS Cache

Source: [`osquery/tables/system/windows/dns_cache.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/dns_cache.cpp)

The `_DNS_CACHE_ENTRY` structure mirrors the undocumented linked-list shape returned by `DnsGetCacheDataTable`. The generator dynamically loads `DNSAPI.dll`, obtains the function address, walks the cache entries, and emits:

- `name`: DNS record name.
- `type`: IANA-style record label such as `A`, `AAAA`, `CNAME`, or `SRV`.
- `flags`: native DNS record flags.

Unknown numeric record types are preserved as their numeric value instead of being discarded.

### Intel Management Engine

Source: [`osquery/tables/system/windows/intel_me.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/intel_me.cpp)

The Intel Management Engine implementation queries the HECI device interface through SetupAPI and overlapped device I/O. `IntelMEInformation` models the protocol and firmware response, including HECI version, protocol information, interface type, and the two firmware response layouts.

The device flow is:

1. Enumerate present device interfaces matching the HECI interface GUID.
2. Open each device path with read and write access and overlapped I/O.
3. Query the HECI version.
4. Try interface types 0, 1, and 2 until the driver accepts a connection command.
5. Send the interface-specific firmware query and validate the response size and reply code.
6. Format the essential firmware version as `major.minor.hotfix-or-revision.build`.

`HdevInfoDeleter`, `HandleDeleter`, and `GenericHandleDeleter` protect SetupAPI and device handles. Each I/O operation uses a four-second timeout. Missing hardware, an occupied driver, malformed responses, or unsupported protocols produce warnings and no result row.

### Kernel Virtual-Address And Speculative Controls

Source: [`osquery/tables/system/windows/kva_speculative_info.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/kva_speculative_info.cpp)

The `_SYSTEM_KERNEL_VA_SHADOW_INFORMATION` and `_SYSTEM_SPECULATION_CONTROL_INFORMATION` structures represent private information classes queried through `NtQuerySystemInformation`. The table reports whether KVA shadowing and branch-prediction or speculative-execution controls are enabled or supported.

The output includes `kva_shadow_enabled`, `kva_shadow_user_global`, `kva_shadow_pcid`, `kva_shadow_inv_pcid`, `bp_mitigations`, `bp_system_policy_disabled`, `bp_microcode_disabled`, `cpu_spec_ctrl_supported`, `cpu_pred_cmd_supported`, `ibrs_support_enabled`, and `stibp_support_enabled`. Unsupported information classes are treated as an unavailable platform capability rather than as a successful affirmative result.

### Prefetch

Source: [`osquery/tables/system/windows/prefetch.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/prefetch.cpp)

The Prefetch implementation parses Windows `.pf` files from the system Prefetch directory or from constrained paths. `PrefetchHeader`, `PrefetchFileInfo`, and `PrefetchVolumeInfo` are normalized models for the binary format; the packed structures model the on-disk layouts for Windows 7, 8, 10, and 11.

The parser:

1. Reads the file as binary data.
2. Detects and decompresses the MAM compressed format with LZXPRESS when required.
3. Validates the SCCA signature and supported version.
4. Extracts the executable filename, Prefetch hash, file size, referenced files, referenced directories, volume serials, volume creation times, last run time, additional run times, and run count.
5. Yields one row per valid file.

A path constraint is expanded before enumeration so callers can limit the work. Malformed offsets, missing terminators, unsupported versions, and decompression failures cause the individual file to be skipped.

### Processes And Memory Maps

Source: [`osquery/tables/system/windows/processes.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/processes.cpp)

This file implements process inventory and process memory-map data. The private structures `_PEB`, `_RTL_USER_PROCESS_PARAMETERS`, `_PROCESS_BASIC_INFORMATION`, `_PROCESS_EXTENDED_BASIC_INFORMATION`, and `_PS_PROTECTION` support querying process internals that are not fully exposed by the basic Toolhelp APIs.

#### Process Inventory

`genProcesses` enumerates processes with Toolhelp, optionally honoring equality constraints on `pid`. It records process identity and parentage, thread count, priority, path, current directory, command line, token identity, elevation, timing, memory usage, I/O counters, handle count, state, protection type, secure-process status, and virtual-process status.

The implementation is deliberately column-aware. It only queries paths, command lines, current directories, tokens, timing, memory, I/O, or handles when the corresponding columns are used. It first attempts broad access and falls back to limited query access. Protected, secure, virtual, inaccessible, or terminated processes may return default sentinel values such as `-1` or an empty string.

The command line is queried with `NtQueryInformationProcess` on newer Windows versions and falls back to reading the PEB on legacy systems. The current directory always requires reading the PEB's process parameters. Process protection is represented using names such as `PsProtectedTypeNone`, `PsProtectedTypeProtectedLight`, and `PsProtectedTypeProtected`.

#### Process Memory Maps

`genProcessMemoryMap` uses a constrained PID set when supplied; otherwise it enumerates active PIDs. For each process it enumerates loaded modules, walks memory regions with `VirtualQueryEx`, formats page permissions, and reports the process ID, address range, allocation offset, module path, and compatibility sentinel fields.

### Registry

Source: [`osquery/tables/system/windows/registry.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/registry.cpp)

The Registry implementation is both a public table generator and a shared service used by other Windows tables. `Constraint` is the table constraint model used while constructing internal registry queries.

`queryKey` opens a supported hive, enumerates subkeys and values, converts registry data types, and emits `key`, `name`, `path`, `type`, `mtime`, and `data`. Binary values are hex encoded, multi-string values are joined with commas, and registry timestamps are converted to Unix time.

The generator supports equality and `LIKE` constraints on `key` and `path`, including recursive glob expansion with a bounded depth. Without a narrowing constraint it starts from the known registry hives. It warns that the service context cannot reliably query the interactive `HKEY_CURRENT_USER` hive and recommends querying the corresponding `HKEY_USERS` SID instead.

Other module components use this service to read AppCompat data, Shimcache, crash-dump configuration, certificates, and package metadata. This makes registry behavior, access permissions, and glob expansion important to the correctness of several tables.

### Security Profile Helper

Source: [`osquery/tables/system/windows/security_profile_info_utils.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/security_profile_info_utils.h)

`SceClientHelper` is a declaration-only helper for the Security Configuration Engine RPC client exported by `scecli.dll`. It dynamically resolves `SceGetSecurityProfileInfo` and `SceFreeMemory`, requests the system security profile, validates the returned pointer, and releases the profile through the matching Windows API.

`SceProfileInfo` models password policy, lockout policy, auditing, log retention, anonymous SID lookup, and administrator or guest-account settings. `SceProfileData` provides scoped ownership and normalizes DWORD values that semantically represent negative maximum values. The helper also exposes a WoW64 check. No implementation file for this helper is included in the supplied component set, so this documentation describes its declared contract rather than asserting a table generator.

### Shimcache

Source: [`osquery/tables/system/windows/shimcache.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/shimcache.cpp)

`ShimcacheData` is the normalized representation of an AppCompatCache entry. The generator reads the active Control Set's `AppCompatCache` registry value, recognizes Windows 8 and Windows 10 binary layouts, decodes the UTF-16 path from hexadecimal data, and converts the stored FILETIME to Unix time.

Rows contain an ordinal `entry`, decoded `path`, `modified_time`, and `execution_flag`. The execution flag is available only for layouts that carry it; otherwise it is emitted as `-1`. Unsupported signatures, malformed lengths, unknown delimiters, and invalid hexadecimal data are logged and skipped. Only `CurrentControlSet` is queried, which intentionally follows the active control set rather than enumerating historical control sets.

### Windows Crashes

Source: [`osquery/tables/system/windows/windows_crashes.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/windows_crashes.cpp)

The crash table discovers user-mode dump folders from the registry's LocalDumps configuration and the current user's `CrashDumps` directory. Each `.dmp` file is opened with the Windows Debugging Engine, symbol configuration is applied, and diagnostic fields are extracted.

The generated data can include dump path and type, UTC dump time, process uptime, PID and TID, OS version, exception code and address, a readable exception message for common memory faults, stack trace, registers, executable path and version, faulting module, current directory, command line, machine name, and username. Debug interfaces are explicitly released by `debugEngineCleanup`. Symbol loading or malformed dumps can limit the fields returned for a row.

### Windows Search

Source: [`osquery/tables/system/windows/windows_search.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/windows_search.cpp)

The Windows Search implementation queries the `SystemIndex` catalog through COM and the Search Collator provider. `windowsToOsqueryColumn` maps common Windows Search properties to stable osquery columns:

| Windows Search Property | Osquery Column | Type |
| --- | --- | --- |
| `system.itemname` | `name` | Text |
| `system.itempathdisplay` | `path` | Text |
| `system.size` | `size` | Integer |
| `system.datecreated` | `date_created` | Integer |
| `system.datemodified` | `date_modified` | Integer |
| `system.fileowner` | `owner` | Text |
| `system.itemtype` | `type` | Text |

Queries may constrain `query`, `sort`, `max_results`, and comma-separated `additional_properties`. The implementation translates user input into provider SQL, converts common DB types and PROPVARIANT values, and stores non-default requested properties as JSON in `properties`. The default result limit is 100. COM sessions, catalogs, query helpers, and data sources are released with scoped guards.

### Windows Security Products

Source: [`osquery/tables/system/windows/windows_security_products.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/windows_security_products.cpp)

`wsc_entry` stores one Windows Security Center product record. The implementation dynamically loads `wscapi.dll`, creates a product-list COM object for each provider, and enumerates firewall, antivirus, and antispyware products.

Rows contain provider `type`, product `name`, `state`, `state_timestamp`, `remediation_path`, and `signatures_up_to_date`. Product states are normalized to `On`, `Off`, `Snoozed`, or `Expired`. API and COM failures are logged per provider so failure to query one provider does not prevent attempts to query the others.

### Windows Update History

Sources: [`osquery/tables/system/windows/windows_update_history.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/windows_update_history.cpp) and [`osquery/tables/system/windows/windows_update_history.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/windows_update_history.h)

`WindowsUpdateHistoryEntry` is the normalized record for a Windows Update history item. The generator creates an `IUpdateSearcher`, obtains the total history count, queries the full collection, extracts each entry, and renders it to a row.

The output includes client application ID, date, description, HRESULT, operation, result code, server selection, service ID, support URL, title, update ID, and update revision. Dates are converted from COM `DATE` values through `SYSTEMTIME` and `FILETIME`. Enumerated operation, result, and server-selection values are converted to stable text such as `Installation`, `Succeeded`, and `WindowsUpdate`. `InterfaceReleaser` supplies RAII cleanup for COM interfaces. Detailed typed errors preserve the operation that failed and its HRESULT.

### WinGet Packages

Source: [`osquery/tables/system/windows/winget_packages.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/windows/winget_packages.cpp)

The WinGet implementation combines per-user SQLite tracking catalogs with machine and user registry state. `WingetRecord` represents a package manifest and its metadata, while `WingetOffreg` stores dynamically resolved Offline Registry API functions.

For each local user, the generator:

1. Locates profile data and identifies the user's SID.
2. Searches packaged and unpackaged WinGet `installed.db` catalog locations.
3. Reads manifest, identity, name, moniker, version, metadata, product-code, upgrade-code, and package-family tables.
4. Selects the latest record for each package ID using WinGet's tracking write time.
5. Confirms that the record is still installed using machine uninstall keys, user uninstall keys, or package-family registry keys.
6. Reads loaded hives directly when a user is not logged on, using temporary copies and `offreg.dll`.

Rows include package ID, name, version, moniker, source, installation time, installed architecture and locale, pinned state, product and upgrade codes, package family names, user ID, and catalog path. Stale catalog records are intentionally filtered out.

## Cross-Component Dependencies

```mermaid
flowchart LR
    Registry["Registry Service"] --> Shims["AppCompat Shims"]
    Registry --> Shimcache["Shimcache"]
    Registry --> Crashes["Windows Crashes"]
    Registry --> Certificates["Certificate Store Context"]

    WindowsTime["Windows Time Conversion"] --> Certificates
    WindowsTime --> Prefetch["Prefetch"]
    WindowsTime --> Processes["Processes"]
    WindowsStrings["Windows String Conversion"] --> Authenticode["Authenticode"]
    WindowsStrings --> Dns["DNS Cache"]
    WindowsStrings --> Search["Windows Search"]

    Users["Users And Groups Helpers"] --> Certificates
    Users --> Processes
    Filesystem["Filesystem Helpers"] --> Authenticode
    Filesystem --> Prefetch
    Filesystem --> Winget["WinGet Packages"]

    Tables["osquery Core Tables API"] --> Registry
    Tables --> Processes
    Tables --> Search
    Tables --> Updates["Windows Update History"]
```

## Operational Considerations

### Constraints And Cost

- Prefer equality constraints for `path`, `pid`, `key`, and `max_results` where supported.
- Authenticode performs cryptographic verification and is intended to be path constrained.
- Prefetch parsing can scan the complete Prefetch directory when no path is supplied.
- Process collection avoids many expensive native calls unless the requested columns require them.
- Windows Search defaults to 100 rows but can be controlled with `max_results`.
- Certificate enumeration may inspect user profile files in addition to registry-backed stores.

### Permissions And Platform Variability

Native APIs can return less information for protected processes, secure processes, inaccessible profiles, unloaded user hives, unsigned files, missing drivers, unavailable DLL exports, or unsupported Windows information classes. Empty fields and negative sentinel values are therefore part of the module's compatibility behavior and should not automatically be interpreted as affirmative security states.

### Resource Lifetime

The implementations use custom deleters, scope guards, explicit COM release wrappers, and Windows cleanup calls for handles, registry keys, certificate contexts, debug interfaces, temporary hive copies, and dynamically loaded libraries. Changes to these paths should preserve ownership boundaries because many generators interact with APIs that allocate through a subsystem-specific allocator.

### Error Handling

Most table generators log a warning or error and skip the affected item rather than failing the entire table. Windows Update history is more aggregate-oriented and returns an empty result when the history query fails. Consumers should distinguish an empty table caused by no system data from an empty table caused by missing permissions, unsupported APIs, or a failed subsystem initialization.

## Maintenance Guidance

When modifying this module:

1. Preserve Windows structure packing and field widths for on-disk and native API layouts.
2. Keep all FILETIME, COM `DATE`, and Windows epoch conversions explicit and consistent.
3. Maintain path and PID constraint handling before adding broad enumeration.
4. Treat dynamically loaded APIs as optional and handle missing exports without dereferencing null function pointers.
5. Keep row column names stable because downstream SQL queries depend on them.
6. Add cleanup for every new native handle, COM interface, certificate context, registry key, or temporary file.
7. Validate behavior on the Windows versions and architectures whose binary layouts are parsed, especially Prefetch, Shimcache, process internals, and certificate stores.

## Source Files Covered

The module documentation covers these supplied implementation units:

- `appcompat_shims.cpp`
- `authenticode.cpp`
- `certificates.cpp`
- `dns_cache.cpp`
- `intel_me.cpp`
- `kva_speculative_info.cpp`
- `prefetch.cpp`
- `processes.cpp`
- `registry.cpp`
- `security_profile_info_utils.h`
- `shimcache.cpp`
- `windows_crashes.cpp`
- `windows_search.cpp`
- `windows_security_products.cpp`
- `windows_update_history.cpp`
- `windows_update_history.h`
- `winget_packages.cpp`
