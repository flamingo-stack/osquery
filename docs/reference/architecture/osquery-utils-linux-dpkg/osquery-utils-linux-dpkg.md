# Osquery Utils Linux Dpkg

## Overview

The Osquery Utils Linux Dpkg module provides a narrow, typed interface for reading installed Debian package metadata through the `libdpkg` API. It validates a DPKG administrative directory, initializes the DPKG database against that directory, enumerates package records, filters packages that are not installed, and converts native DPKG structures into osquery-owned `Package` values.

The module is a Linux utility layer rather than a query table itself. Callers receive an `Expected` result containing either a vector of package records or a stable module-specific error code. Ownership of the native DPKG package array is isolated behind `PkgArray`, while `DpkgQuery` implements the `IDpkgQuery` interface.

## Scope And Platform

The module is implemented under `osquery/utils/linux/dpkg` and depends on the DPKG C headers `dpkg/pkg-array.h` and `dpkg/pkg-show.h`. Its purpose is specifically to inspect a DPKG database, so it is meaningful on Linux systems using the Debian package database format.

The provided module tree identifies four core components across three headers:

- `IDpkgQuery::Package` defines the normalized package record returned to osquery callers.
- `DpkgQuery::pkg_array` and `DpkgQuery::pkginfo` represent the native DPKG structures consumed while enumerating packages.
- `PkgArray::pkg_array` is the native array owned by the RAII wrapper.

The repository ecosystem snapshot records no upstream artifacts or downstream consumers for this repository. That snapshot has partial coverage, so the absence of consumers should not be interpreted as proof that no external code uses the module.

## Architecture Overview

The module has three layers. `IDpkgQuery` defines the public contract and error vocabulary. `DpkgQuery` validates and configures the DPKG database, then maps native records into `Package` values. `PkgArray` owns and sorts the native package array and destroys it when the wrapper leaves scope.

```mermaid
flowchart TD
    Caller["osquery caller"] --> Factory["IDpkgQuery::create"]
    Factory --> Query["DpkgQuery"]
    Query --> Validate["Validate DPKG admin directory"]
    Validate --> Init["Initialize libdpkg database"]
    Init --> Array["PkgArray RAII wrapper"]
    Array --> Native["libdpkg pkg_array and pkginfo"]
    Native --> Filter["Exclude not-installed packages"]
    Filter --> Map["Map fields into Package"]
    Map --> Result["Expected PackageList"]
    Query --> Errors["ErrorCode"]
    Errors --> Result
```

## Public Contract

### IDpkgQuery

`IDpkgQuery` is the abstract entry point for package discovery. It exposes a factory, a package-list operation, and error-to-description conversion:

- `create(const std::string& dpkg_admindir)` constructs an implementation while converting construction failures into `Expected` errors.
- `getPackageList()` returns `PackageList`, which is a `std::vector<Package>`.
- `getErrorCodeDescription()` maps an `ErrorCode` to human-readable text.
- Copy construction and copy assignment are disabled, and the interface is managed through `std::unique_ptr`.

### Package

`IDpkgQuery::Package` is the module's normalized output record. Every field is represented as a string so that native DPKG values can be exposed without leaking DPKG ownership or pointer semantics:

| Field | Source or meaning |
| --- | --- |
| `name` | Package name returned by `pkg_name` |
| `version` | Installed version formatted by `versiondescribe` |
| `source` | Installed source package when available |
| `size` | Installed size when available |
| `arch` | Architecture formatted by `dpkg_arch_describe` |
| `revision` | Installed version revision |
| `status` | Combined desired state, error flag, and package status |
| `status_string` | Reserved output field in the public record; it is not populated by the shown callback |
| `maintainer` | Maintainer when available |
| `section` | DPKG section when available |
| `priority` | Priority name returned by `pkg_priority_name` |

The callback populates all fields shown above except `status_string`. This distinction is important to callers that serialize the complete `Package` structure: an empty `status_string` does not necessarily indicate missing package metadata.

## Construction And Validation

`IDpkgQuery::create` is the safe construction boundary. It allocates `DpkgQuery` and catches two classes of failure:

1. A DPKG-specific `ErrorCode` thrown during administrative-directory validation is returned unchanged.
2. `std::bad_alloc` is translated to `MemoryAllocationFailure`.

The `DpkgQuery` constructor validates the supplied path before configuring the native library:

1. The path must be a directory; otherwise construction fails with `InvalidAdminDirPath`.
2. The directory must contain a readable `status` file at the expected DPKG status-file location; otherwise construction fails with `NotADpkgAdminDir`.
3. After validation, the constructor calls `dpkg_program_init`, sets the filesystem directory, and sets the DPKG database directory to the supplied administrative path.

```mermaid
flowchart TD
    Start["Create with admin directory"] --> IsDir{{"Directory exists?"}}
    IsDir -->|"no"| Invalid["InvalidAdminDirPath"]
    IsDir -->|"yes"| Status["Check readable status file"]
    Status -->|"no"| NotDpkg["NotADpkgAdminDir"]
    Status -->|"yes"| Configure["Configure libdpkg paths"]
    Configure --> Ready["Return IDpkgQuery pointer"]
```

## Package Enumeration Flow

`DpkgQuery::getPackageList` opens the DPKG status database through the native `ModstatDB` helper and creates a fresh `PkgArray`. The array is initialized from the DPKG hash and sorted by non-ambiguous package name and architecture.

Before iteration, entries whose native status is `PKG_STAT_NOTINSTALLED` are replaced with null pointers. The native `pkg_array_foreach` routine then invokes an adapter callback. The adapter converts its opaque data pointer back to `PackageList` and delegates to `DpkgQuery::packageIteratorCallback`.

The callback performs the field mapping and appends the completed record to the output vector. If no records survive enumeration, `getPackageList` returns `NoPackagesFound`; otherwise it returns the populated list.

```mermaid
sequenceDiagram
    participant Caller
    participant Query as "DpkgQuery"
    participant Dpkg as "libdpkg"
    participant Array as "PkgArray"

    Caller->>Query: getPackageList()
    Query->>Dpkg: Open status database
    Query->>Array: Create and sort package array
    Array-->>Query: Native package array
    Query->>Query: Null out not-installed entries
    Query->>Dpkg: Iterate package array
    Dpkg->>Query: Invoke package callback
    Query->>Query: Map native fields to Package
    Query-->>Caller: Expected PackageList or error
```

## Native Resource Ownership

`PkgArray` is a non-copyable RAII wrapper around `struct pkg_array`. Its constructor initializes the array from the DPKG hash and sorts it. Its destructor calls `pkg_array_destroy`, ensuring cleanup occurs when `getPackageList` returns or an error interrupts processing.

The wrapper exposes a mutable reference through `get()`. This is required by the DPKG iteration and filtering operations, but it also means the wrapper must remain alive for the entire period in which native array entries are accessed. The current implementation satisfies that lifetime requirement by keeping the wrapper local to `getPackageList` and performing all conversion before returning.

The header defines `LIBDPKG_VOLATILE_API` before including DPKG headers. This acknowledges the volatility of the native API and is required for those headers to compile correctly.

## Error Handling

The module's error vocabulary is defined by `IDpkgQuery::ErrorCode`:

| Error code | When it is returned |
| --- | --- |
| `MemoryAllocationFailure` | Allocation of the query object fails |
| `InvalidAdminDirPath` | The supplied administrative path is not a directory |
| `NotADpkgAdminDir` | The expected DPKG status file is absent or unreadable |
| `NoPackagesFound` | Enumeration produces no installed package records |
| `PermissionError` | Reserved for permission-related failures represented by the interface |

Construction errors are returned by `create`, while enumeration errors are returned by `getPackageList`. Consumers should inspect the `Expected` result rather than assuming that a returned pointer or package list is valid.

## Field Mapping Details

The native callback derives package metadata as follows:

- Name is formatted with `pkg_name` using the non-ambiguous naming mode.
- Version is formatted from the installed version using `versiondescribe`.
- Architecture is formatted with `dpkg_arch_describe`.
- Revision is copied from the installed version structure.
- Priority is converted with `pkg_priority_name`.
- Section, installed size, source, and maintainer are copied only when their native pointers are non-null.
- Status is assembled from the DPKG desired-state, error-flag, and status names, separated by spaces.

The callback moves the completed `Package` into the output vector. Native DPKG pointers are therefore used only during callback execution; the returned list owns independent `std::string` values.

## Lifecycle And Threading Considerations

Each query object configures process-level or library-level DPKG state in its constructor. The supplied code does not establish a thread-safety boundary around DPKG initialization or database access. Callers should therefore follow the surrounding osquery execution model and avoid assuming that independent concurrent `DpkgQuery` instances can safely reconfigure global DPKG state without coordination.

The query object is polymorphic and has a virtual destructor. It is intended to be held through `IDpkgQuery::Ptr`, while the native array is scoped to one enumeration operation. This design limits the lifetime of native package records and prevents callers from retaining pointers into `pkg_array` after the operation completes.

## Maintenance Notes

Changes to this module should preserve the separation between the public normalized model and native DPKG structures. In particular:

- Add new output fields to `IDpkgQuery::Package` deliberately, then populate them in the callback.
- Keep native cleanup in `PkgArray`; do not expose ownership of `struct pkg_array` to callers.
- Preserve validation before calls that configure the DPKG database.
- Return a defined `ErrorCode` for new failure paths so callers can produce stable diagnostics.
- Recheck the behavior of `pkg_array_foreach` if filtering semantics change, because the current implementation nulls entries in the native array before iteration.

## Source Files

The implementation is organized into these verified source headers:

- [`idpkgquery.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/linux/dpkg/idpkgquery.h) defines the interface, error codes, package model, and factory contract.
- [`dpkgquery.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/linux/dpkg/dpkgquery.h) declares the DPKG-backed implementation and conversion callback.
- [`pkgarray.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/linux/dpkg/pkgarray.h) defines the RAII wrapper for the native package array.
