# Osquery Core Windows

## Overview

The Osquery Core Windows module provides the Windows-specific runtime primitives used by osquery components that inspect operating-system objects or query Windows Management Instrumentation (WMI). It is a focused support layer rather than a user-facing table module. The module contains two complementary areas:

- **Native NT API declarations** in `osquery/core/windows/ntapi.h`, including Windows object-manager, symbolic-link, system-information, and handle-information types and function-pointer signatures.
- **WMI request support** in `osquery/core/windows/wmi.h`, including COM lifetime management, WMI method arguments, typed result extraction, query execution, and method invocation.

The code is part of the `flamingo-stack/osquery` repository and is licensed under the repository's Apache-2.0 or GPL-2.0-only dual-license expression.

## Purpose and Scope

Osquery is a cross-platform system-observation engine. Most platform-independent behavior lives in shared core modules, while this module supplies Windows integration points needed by Windows tables and services.

The Osquery Core Windows module is responsible for:

1. Representing selected native Windows data structures without depending on undocumented application-level wrappers.
2. Describing dynamically resolved Native API entry points such as object queries, directory enumeration, symbolic-link inspection, and system-information queries.
3. Managing WMI COM interfaces with RAII so that enumerators, locators, services, and result objects release their COM references.
4. Converting WMI `VARIANT` values into osquery-facing C++ scalar, string, date-time, and vector values.
5. Exposing a uniform request/result abstraction that higher-level Windows tables can use without repeating WMI setup and enumeration code.

This module does not itself define a SQL table, event subscriber, configuration provider, or database. Those consumers are separate modules that use these primitives to implement platform-specific functionality.

## Architecture Overview

The module has a low-level Native API layer and a higher-level WMI layer. Both are included through osquery's Windows system utility definitions and are intended to be used by Windows-specific consumers.

```mermaid
flowchart LR
    Consumer["Windows table or service"] --> Wmi["WMI request layer"]
    Consumer --> Nt["Native API declarations"]
    Wmi --> Com["COM and WMI interfaces"]
    Wmi --> Convert["Typed result conversion"]
    Nt --> ObjectMgr["Windows object manager"]
    Nt --> SystemInfo["Windows system information"]
    Com --> Windows["Windows runtime"]
    ObjectMgr --> Windows
    SystemInfo --> Windows
```

### Layer Responsibilities

| Layer | Source | Responsibility |
| --- | --- | --- |
| Native API declarations | `osquery/core/windows/ntapi.h` | Defines ABI-compatible types, constants, enumerations, and function-pointer signatures for selected Native API operations. |
| WMI lifetime and request support | `osquery/core/windows/wmi.h` | Owns WMI interfaces, creates requests, stores results, reports status, and invokes WMI methods. |
| WMI value access | `WmiResultItem` in `wmi.h` | Reads named WMI properties into C++ values and vectors. |
| WMI method arguments | `WmiMethodArgs` in `wmi.h` | Builds named `VARIANT` arguments for WMI method calls. |

## Module Subsections

The implementation is documented in two generated subsections:

- [Native API](native_api.md) covers the ABI-compatible structures, information classes, constants, and native routine signatures from `ntapi.h`.
- [WMI Support](wmi_support.md) covers COM ownership, WMI request construction, typed result extraction, method arguments, and method invocation from `wmi.h`.

## Native API Support

### Data Types

The Native API header defines the following structures in the `osquery` namespace:

- `UNICODE_STRING` stores a UTF-16 buffer together with its current length and capacity in bytes. `Buffer` is a caller-managed wide-character pointer.
- `OBJECT_ATTRIBUTES` describes the name, root directory, attributes, and security-related fields used when opening an object-manager object.
- `SYSTEM_HANDLE_INFORMATION` describes a system handle record, including owning process ID, object type number, handle value, object pointer, and granted access mask.
- `OBJDIR_INFORMATION` represents an object-directory entry with an object name, object type name, and trailing data area.

The header also publishes the underscored structure names used by the Windows ABI: `_UNICODE_STRING`, `_OBJECT_ATTRIBUTES`, `_SYSTEM_HANDLE_INFORMATION`, and `_OBJDIR_INFORMATION`. The typedef aliases provide the corresponding conventional names and pointer aliases.

### Constants and Enumerations

The header supplies a small set of constants used by Native API callers:

- `STATUS_SUCCESS` identifies a successful `NTSTATUS` result.
- `OBJ_CASE_INSENSITIVE` requests case-insensitive object-name handling.
- `DIRECTORY_QUERY` permits directory queries.
- `SYMBOLIC_LINK_QUERY` permits symbolic-link queries.

Two enumerations classify Native API operations:

- `SYSTEM_INFORMATION_CLASS` includes processor, performance, time-of-day, path, and process information classes.
- `OBJECT_INFORMATION_CLASS` includes basic, name, type, all-types, and handle information classes.

These declarations allow consumers to describe requests while keeping platform-specific constants in one header.

### Function-Pointer Contracts

The header declares function-pointer types for dynamically accessed Native API procedures:

| Contract | Operation |
| --- | --- |
| `ZwQueryObject` | Retrieves information about a Windows object handle. |
| `ZwQuerySystemInformation` | Retrieves information for a selected system-information class. |
| `NTCLOSE` | Closes a Native API handle. |
| `NTOPENDIRECTORYOBJECT` | Opens an object-manager directory. |
| `NTQUERYDIRECTORYOBJECT` | Enumerates entries in an object-manager directory. |
| `NTOPENSYMBOLICLINKOBJECT` | Opens a symbolic-link object. |
| `NTQUERYSYMBOLICLINKOBJECT` | Retrieves the target of a symbolic link. |

The declarations describe parameter layout and return types; they do not load the procedures or perform calls by themselves. A consumer remains responsible for resolving the entry points, preparing valid buffers, checking `NTSTATUS`, and releasing handles.

## WMI Support

### COM Lifetime Management

`impl::WmiObjectDeleter` is a custom deleter for `IUnknown`-derived COM interfaces. Its call operator checks for a non-null pointer and invokes `Release()`. It is used by `std::unique_ptr` members in WMI result and request objects, giving those objects deterministic COM reference cleanup when they are destroyed or moved.

This ownership model applies to:

- `IWbemClassObject` instances held by `WmiResultItem`.
- `IEnumWbemClassObject` enumerators held by `WmiRequest`.
- `IWbemLocator` instances held by `WmiRequest`.
- `IWbemServices` instances held by `WmiRequest`.

### WMI Method Arguments

`WmiMethodArgsMap` maps argument names to `VARIANT` values. `WmiMethodArgs` wraps that map and provides:

- A default constructor for an empty argument set.
- Move construction for transferring ownership of argument values.
- A deleted copy constructor to avoid accidental copying of variant-managed data.
- A destructor responsible for releasing stored argument resources.
- The templated `Put` method for adding a named method argument.
- `GetArguments` for read-only access to the completed argument map.

The class is designed primarily for `WmiRequest::ExecMethod`. Callers construct the argument set, add values by WMI parameter name, and pass it to the method invocation.

### WMI Result Items

`WmiResultItem` owns one `IWbemClassObject` and exposes typed accessors. Its move constructor and move assignment operator transfer the unique COM pointer, so a result can be stored in a vector without duplicating the underlying COM reference.

The supported access patterns are:

- `PrintType` for inspecting the WMI type associated with a named property.
- `GetBool` for Boolean values.
- `GetDateTime` for local or non-local `FILETIME` values.
- `GetUChar`, `GetUnsignedShort`, and `GetUnsignedInt32` for unsigned integer widths.
- `GetLong`, `GetUnsignedLong`, `GetLongLong`, and `GetUnsignedLongLong` for signed and unsigned integer values.
- `GetString` overloads for UTF-8-oriented `std::string` and wide `std::wstring` access.
- `GetVectorOfStrings` for multi-valued string properties.
- `GetVectorOfLongs` for multi-valued long properties.

Each accessor accepts a property name and an output reference, returning an osquery `Status`. Consumers should check that status before using the output value.

### WMI Request Lifecycle

`WmiRequest::CreateWmiRequest` is the construction entry point. It accepts a query string and an optional namespace, defaulting to `ROOT\\CIMV2`. The factory returns `Expected<WmiRequest, WmiError>`, allowing construction failures to be distinguished from an empty result set or a failed individual property conversion.

A successfully constructed request retains:

- The request `Status`.
- The HRESULT that ended enumeration through `getEnumerationResult`.
- A vector of `WmiResultItem` objects returned by `results()`.
- The WMI enumerator, locator, and services interfaces required for the request.

`WmiError::ConstructionError` represents failure to construct the request object. After construction, callers can inspect `getStatus()` and `getEnumerationResult()` to distinguish request status from enumeration completion.

### WMI Method Invocation Flow

`ExecMethod` invokes a named WMI method on a `WmiResultItem`. It accepts the target object, method name, `WmiMethodArgs`, and an output `WmiResultItem`. The method returns an osquery `Status` and leaves the output object available when the WMI call produces a result.

```mermaid
sequenceDiagram
    participant Caller as "Windows consumer"
    participant Request as "WmiRequest"
    participant Services as "IWbemServices"
    participant Object as "IWbemClassObject"

    Caller->>Request: CreateWmiRequest(query, namespace)
    Request->>Services: Execute WMI query
    Services-->>Request: Enumerated class objects
    Request-->>Caller: Results and status
    Caller->>Request: ExecMethod(object, name, arguments)
    Request->>Object: Read method metadata
    Request->>Services: Invoke method
    Services-->>Request: Method result object
    Request-->>Caller: Status and output result
```

## Data and Error Flow

The typical read path is:

1. A Windows consumer supplies a WMI query and, when needed, a namespace.
2. `WmiRequest` creates the locator and service connection, executes the query, and enumerates class objects.
3. Each object is wrapped by `WmiResultItem` and stored with COM ownership.
4. The consumer requests a property by name using an appropriately typed accessor.
5. The accessor converts the underlying WMI `VARIANT` into the requested C++ output and returns `Status`.
6. Request and result objects release their COM interfaces automatically when they leave scope.

```mermaid
flowchart TD
    Start["Consumer supplies WMI query"] --> Create["Create WmiRequest"]
    Create --> Check{{"Construction succeeded?"}}
    Check -->|"No"| Error["Handle ConstructionError"]
    Check -->|"Yes"| Enumerate["Enumerate WMI objects"]
    Enumerate --> Store["Store WmiResultItem objects"]
    Store --> Read["Read named property"]
    Read --> Convert["Convert VARIANT to C++ value"]
    Convert --> Status{{"Status succeeded?"}}
    Status -->|"No"| PropertyError["Handle conversion or query error"]
    Status -->|"Yes"| Return["Use typed value"]
    Return --> Cleanup["Release COM interfaces"]
    Error --> Cleanup
    PropertyError --> Cleanup
```

## Integration Boundaries

### Shared Osquery Types

The WMI header includes osquery system definitions and table abstractions. Its public methods therefore use osquery-native `Status` and `Expected` results rather than exposing all COM and HRESULT details to callers. Windows consumers can integrate WMI values into table rows while keeping platform error handling consistent with the rest of osquery.

### Windows Consumers

The module is a support dependency for Windows-specific functionality such as system inspection, process and object analysis, and WMI-backed data collection. The module tree identifies separate Windows event and table modules that provide those higher-level features. Those modules should own table schemas, event subscription behavior, and query policy; Osquery Core Windows should remain focused on reusable Windows access mechanisms.

### Native API Versus WMI

The two access mechanisms serve different purposes:

- Use the Native API declarations when a consumer needs object-manager metadata, symbolic-link targets, system-information classes, or handle records that are not naturally represented by WMI.
- Use WMI when the operating system exposes the requested data as a management class or method and the consumer benefits from typed property extraction and query enumeration.

Neither layer automatically falls back to the other. A consumer must select the appropriate mechanism and handle the failure modes of that mechanism.

## Operational and Safety Considerations

- Native API calls use raw handles, pointers, caller-provided buffers, and status codes. Callers must validate buffer sizes, returned lengths, and handles before dereferencing data.
- `UNICODE_STRING::Length` and `MaximumLength` are byte counts in the Windows ABI, not character counts. Consumers should preserve that convention when constructing or reading values.
- WMI property names and method names are runtime inputs to the helper layer. Consumers should use the names defined by the target WMI class and check every returned `Status`.
- WMI `VARIANT` values may require type conversion and resource cleanup. Prefer the provided typed accessors and `WmiMethodArgs::Put` rather than manipulating raw variants at each call site.
- COM interfaces are non-copyable resources in this design. Move WMI request and result objects when transferring ownership; do not introduce raw owning pointers.
- WMI query completion is represented separately from request status. Consumers should inspect both `getStatus()` and `getEnumerationResult()` when diagnosing incomplete or failed enumeration.

## Component Inventory

### Native API Components

The `ntapi.h` component set consists of the public and ABI names for `UNICODE_STRING`, `OBJECT_ATTRIBUTES`, `SYSTEM_HANDLE_INFORMATION`, and `OBJDIR_INFORMATION`, plus the supporting enumerations, constants, and function-pointer contracts described above.

### WMI Components

The `wmi.h` component set includes `WmiObjectDeleter`. The same file also defines the related `WmiMethodArgs`, `WmiResultItem`, `WmiError`, and `WmiRequest` classes that form the usable WMI abstraction around that deleter.

## Source Files

- [`osquery/core/windows/ntapi.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/core/windows/ntapi.h)
- [`osquery/core/windows/wmi.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/core/windows/wmi.h)

## Summary

Osquery Core Windows centralizes the platform-specific mechanics needed by Windows functionality in osquery. The Native API declarations provide carefully shaped contracts for low-level object and system inspection, while the WMI layer offers RAII-managed queries, typed property access, and method invocation. Together they keep Windows implementation details out of higher-level tables and services while preserving explicit status handling and resource ownership.
