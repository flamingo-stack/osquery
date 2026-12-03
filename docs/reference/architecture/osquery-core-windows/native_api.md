# Native API

The Native API module defines the Windows Native API data contracts and dynamically callable function signatures used by osquery's Windows-specific code. It does not implement a query engine or expose a public service endpoint. Instead, it supplies the ABI-compatible structures, constants, enumerations, and function-pointer types required to inspect Windows objects, directories, symbolic links, processes, and system handles.

The module is implemented in [`osquery/core/windows/ntapi.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/core/windows/ntapi.h). Its declarations are in the `osquery` namespace and are protected by `#pragma once` so they can be included by multiple Windows translation units without duplicate definitions.

## Purpose And Scope

Native Api provides a small compatibility layer around Windows Native API concepts that are not necessarily represented by the higher-level Win32 APIs used elsewhere in osquery. Its responsibilities are to:

- Define status and access constants needed by Native API callers.
- Model Unicode object names and the attributes used when opening kernel objects.
- Represent system-handle and object-directory records returned by native queries.
- Enumerate the supported system-information and object-information request classes.
- Describe the calling signatures for dynamically resolved native routines.
- Keep these declarations grouped in one Windows-specific header instead of duplicating ABI definitions across tables and services.

The header contains declarations only. It does not resolve function addresses, open handles, allocate result buffers, enumerate records, or translate native status values into query results.

## Architectural Context

Native Api sits below Windows consumers that need low-level object information. A consumer supplies the structures and constants from this module, resolves or receives the corresponding native routine addresses, performs a call, and interprets the returned buffer using the record definitions declared here.

```mermaid
flowchart TD
    Consumer["Windows Consumer"] --> Contracts["Native Api Declarations"]
    Contracts --> Structs["ABI-Compatible Structures"]
    Contracts --> Enums["Information Class Enumerations"]
    Contracts --> Signatures["Native Routine Signatures"]
    Signatures --> Windows["Windows Native API"]
    Windows --> Buffers["Returned Information Buffers"]
    Buffers --> Structs
```

The module is part of the Windows portion of osquery's core code. Higher-level Windows tables or utilities remain responsible for policy, error handling, buffer management, and conversion into osquery rows. Those responsibilities are intentionally outside this header.

## Declaration Inventory

| Declaration group | Definitions | Role |
| --- | --- | --- |
| Status and access constants | `NTSTATUS`, `STATUS_SUCCESS`, `OBJ_CASE_INSENSITIVE`, `DIRECTORY_QUERY`, `SYMBOLIC_LINK_QUERY` | Establish native status and object-access values used by callers. |
| System information classes | `SYSTEM_INFORMATION_CLASS` | Selects the category of system data requested from `ZwQuerySystemInformation`. |
| Object information classes | `OBJECT_INFORMATION_CLASS` | Selects the category of object metadata requested from `ZwQueryObject`. |
| Unicode and object metadata | `UNICODE_STRING`, `OBJECT_ATTRIBUTES` | Describes counted UTF-16 strings and object-open parameters. |
| System handle records | `SYSTEM_HANDLE_INFORMATION` | Represents process, type, handle, object, and access data for a system handle. |
| Object-directory records | `OBJDIR_INFORMATION` | Represents an object name, object type name, and variable trailing data. |
| Native routine signatures | `ZwQueryObject`, `ZwQuerySystemInformation`, `NTCLOSE`, `NTOPENDIRECTORYOBJECT`, `NTQUERYDIRECTORYOBJECT`, `NTOPENSYMBOLICLINKOBJECT`, `NTQUERYSYMBOLICLINKOBJECT` | Defines the callable ABI expected by native routine pointers. |

## Data Structures

### Unicode String

`UNICODE_STRING` is a counted UTF-16 string descriptor:

- `Length` contains the number of bytes currently used by the string.
- `MaximumLength` contains the allocated capacity in bytes.
- `Buffer` points to the UTF-16 character storage.

The descriptor is not required to be null terminated. Consumers must use `Length` when constructing a safe string view and must not assume that `Buffer` can be read beyond the declared length.

The header also declares `PUNICODE_STRING`, a pointer alias used by object-opening and symbolic-link routines.

### Object Attributes

`OBJECT_ATTRIBUTES` packages the parameters needed to open or create a native object:

- `Length` identifies the size of the structure.
- `RootDirectory` optionally scopes the object name beneath an existing directory handle.
- `ObjectName` points to a `UNICODE_STRING` containing the object path.
- `Attributes` carries flags such as `OBJ_CASE_INSENSITIVE`.
- `SecurityDescriptor` and `SecurityQualityOfService` provide optional security-related inputs.

The associated `POBJECT_ATTRIBUTES` alias is used by directory and symbolic-link open signatures.

### System Handle Information

`SYSTEM_HANDLE_INFORMATION` describes one system handle record. Its fields identify:

- The owning `ProcessId`.
- The kernel object category through `ObjectTypeNumber`.
- Native handle flags through `Flags`.
- The process-local `Handle` value.
- The referenced kernel object through `Object`.
- The permissions granted in `GrantedAccess`.

The `PSYSTEM_HANDLE_INFORMATION` alias allows callers to process arrays of records returned in a system-information buffer. The header defines the record shape, while the caller must determine the returned buffer layout and record count.

### Object Directory Information

`OBJDIR_INFORMATION` describes one entry returned while querying an object directory:

- `ObjectName` contains the entry name.
- `ObjectTypeName` contains the native object type name.
- `Data[1]` begins variable-length trailing data.

Because the final byte array is a variable-data marker rather than a complete payload declaration, callers must use the return length from the native routine and validate buffer boundaries before reading beyond the fixed fields.

The `_UNICODE_STRING`, `_OBJECT_ATTRIBUTES`, `_SYSTEM_HANDLE_INFORMATION`, and `_OBJDIR_INFORMATION` tags are the underlying C structure tags. The typedef names without the leading underscore are the names normally used by consumers.

## Information Class Enumerations

### System Information Classes

`SYSTEM_INFORMATION_CLASS` supplies the request values declared by this header:

- `SystemProcessorInformation`
- `SystemPerformanceInformation`
- `SystemTimeOfDayInformation`
- `SystemPathInformation`
- `SystemProcessInformation`

These values are passed to `ZwQuerySystemInformation` to select the requested system-information format. The corresponding output layout is determined by the selected class and is not represented by one universal structure in this module.

### Object Information Classes

`OBJECT_INFORMATION_CLASS` supplies the object metadata request values:

- `ObjectBasicInformation`
- `ObjectNameInformation`
- `ObjectTypeInformation`
- `ObjectAllTypesInformation`
- `ObjectHandleInformation`

These values are passed to `ZwQueryObject`. The caller must allocate and interpret the output buffer according to the selected information class.

## Native Routine Contracts

The function-pointer typedefs describe the expected signatures of native routines. They allow a consumer to store resolved addresses without repeating the calling convention and parameter list.

```mermaid
flowchart LR
    Init["Prepare Object Attributes"] --> OpenDir["NTOPENDIRECTORYOBJECT"]
    OpenDir --> QueryDir["NTQUERYDIRECTORYOBJECT"]
    QueryDir --> DirInfo["OBJDIR_INFORMATION"]
    Init --> OpenLink["NTOPENSYMBOLICLINKOBJECT"]
    OpenLink --> QueryLink["NTQUERYSYMBOLICLINKOBJECT"]
    QueryLink --> LinkInfo["UNICODE_STRING"]
    Handle["Existing Handle"] --> QueryObj["ZwQueryObject"]
    QueryObj --> ObjInfo["Object Information Buffer"]
    System["System Request"] --> QuerySystem["ZwQuerySystemInformation"]
    QuerySystem --> SystemInfo["System Information Buffer"]
    OpenDir --> Close["NTCLOSE"]
    OpenLink --> Close
```

### Object And System Queries

`ZwQueryObject` accepts a handle, an `OBJECT_INFORMATION_CLASS`, an output buffer, its byte length, and an optional returned-length pointer. It is the general object metadata query contract.

`ZwQuerySystemInformation` accepts a `SYSTEM_INFORMATION_CLASS`, an output buffer, its byte length, and an optional returned-length pointer. It is the general system-information query contract.

Both routines use `NTSTATUS` as their result type. A caller should inspect the returned status before interpreting output data and should use the returned length when deciding how much of a buffer is valid.

### Directory Operations

`NTOPENDIRECTORYOBJECT` opens an object directory with a requested `ACCESS_MASK` and `OBJECT_ATTRIBUTES`.

`NTQUERYDIRECTORYOBJECT` enumerates entries from an opened directory. Its parameters include:

- The directory handle.
- A caller-owned output buffer and byte length.
- `ReturnSingleEntry`, which controls whether one or multiple entries are returned.
- `RestartScan`, which controls enumeration position.
- A caller-owned `Context` value for continuation.
- An optional `ReturnLength` for the amount of output produced.

The caller owns the enumeration loop and must validate each returned record before advancing to another entry.

### Symbolic-Link Operations

`NTOPENSYMBOLICLINKOBJECT` opens a symbolic link using desired access and object attributes.

`NTQUERYSYMBOLICLINKOBJECT` writes the target path into a caller-provided `UNICODE_STRING` and reports the number of bytes returned. The destination descriptor and its backing storage must remain valid for the duration of the call.

### Handle Closure

`NTCLOSE` closes a native handle and returns an `NTSTATUS`. It is used for handles obtained from directory and symbolic-link open operations, as well as other native handles when the consumer owns their lifetime.

## Typical Processing Flow

The following flow describes how a Windows consumer can use the declarations without implying an implementation that is not present in this module.

```mermaid
flowchart TD
    Start["Start Native Inspection"] --> Resolve["Resolve Native Routine"]
    Resolve --> BuildName["Build UNICODE_STRING"]
    BuildName --> BuildAttrs["Build OBJECT_ATTRIBUTES"]
    BuildAttrs --> Open["Open Directory Or Link"]
    Open --> CheckOpen{{"Open Succeeded?"}}
    CheckOpen -->|"No"| Report["Report Or Handle NTSTATUS"]
    CheckOpen -->|"Yes"| Query["Query Native Information"]
    Query --> Validate["Validate Returned Length"]
    Validate --> Interpret["Interpret Declared Record"]
    Interpret --> Close["Close Handle"]
    Close --> Finish["Finish Inspection"]
```

A robust consumer generally follows these boundaries:

1. Resolve or obtain the desired function pointer using the platform-specific loading mechanism.
2. Initialize counted strings and object attributes with correct sizes and lifetimes.
3. Request only the access needed for the operation, such as `DIRECTORY_QUERY` or `SYMBOLIC_LINK_QUERY`.
4. Check every `NTSTATUS` result before reading a buffer or using a handle.
5. Treat returned lengths as authoritative and validate variable-length data.
6. Close successfully opened handles on every exit path.

## Safety And Compatibility Considerations

### ABI And Calling Convention

The native routine typedefs use `WINAPI` and Windows-specific types such as `HANDLE`, `ACCESS_MASK`, `PULONG`, and `PWCHAR`. Consumers must compile this header in a compatible Windows environment and must not substitute platform-independent types for these parameters when assigning function addresses.

### Buffer Ownership

All output buffers shown in the function signatures are caller-provided. The Native Api module does not allocate or free them. A consumer must ensure that buffers remain writable for the entire call and must size them according to the requested information class.

### Counted Strings

`UNICODE_STRING` uses byte counts rather than character counts. Consumers converting the value to another string representation must account for UTF-16 code-unit width and must avoid reading until a null terminator unless termination has been independently established.

### Variable-Length Records

Both native information APIs and `OBJDIR_INFORMATION` can describe data whose size is known only at runtime. Consumers should handle insufficient-buffer statuses by resizing and retrying where appropriate, while guarding against integer overflow and malformed lengths.

### Handle Lifetime

A handle returned by a successful open operation is a resource. If subsequent querying fails, the handle still requires closure. Cleanup behavior belongs to the consumer rather than to this declaration-only module.

## Responsibilities By Layer

| Layer | Responsibility |
| --- | --- |
| Native Api | Declare constants, enums, structure layouts, pointer aliases, and routine signatures. |
| Windows consumer | Resolve routines, initialize inputs, allocate buffers, call routines, validate statuses, and close handles. |
| Osquery integration | Translate validated native data into tables, events, logs, or other osquery-facing results. |
| Windows operating system | Implement the native routines and return status values and information buffers. |

This separation keeps platform ABI details centralized while preventing the declaration header from taking on policy or resource-management behavior.

## Limitations

The header intentionally does not define:

- Implementations of any `Zw*` or `Nt*` routine.
- Dynamic library or symbol-resolution logic.
- Complete output structures for every information class.
- A universal native-status-to-error-message mapping.
- A buffer-sizing strategy for each Windows version.
- A public osquery table schema.

Those concerns must be documented and tested by the consumers that use these declarations.

## Summary

Native Api is the Windows ABI declaration layer for low-level osquery integrations. Its eight core data declarations establish the shapes of Unicode strings, object attributes, system handles, and object-directory entries, while its enumerations and function-pointer typedefs describe how consumers select and invoke native queries. Correct use depends on strict status checking, counted-string handling, variable-length buffer validation, and deterministic handle cleanup.
