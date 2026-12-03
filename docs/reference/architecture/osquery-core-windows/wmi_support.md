# WMI Support

The WMI Support module provides the Windows Management Instrumentation (WMI) helper types used by osquery to execute WMI queries, read typed property values, invoke WMI methods, and manage COM interface ownership safely. It is implemented in `osquery/core/windows/wmi.h` and is part of the Windows-specific core support layer.

The module centers on `WmiRequest`, `WmiResultItem`, and `WmiMethodArgs`. Its core component, `osquery::impl::WmiObjectDeleter`, supplies the ownership boundary that releases WMI and COM interfaces when their smart pointers are destroyed.

## Scope And Responsibilities

Wmi Support is responsible for:

- Owning WMI interfaces through `std::unique_ptr` with a COM-aware deleter.
- Creating a request against a WMI namespace, defaulting to `ROOT\\CIMV2`.
- Enumerating query results and exposing them as movable `WmiResultItem` objects.
- Converting WMI `VARIANT` values into common C++ scalar, string, date-time, and vector types.
- Constructing named arguments for WMI method calls.
- Executing a method against a returned WMI object and placing the method result in another `WmiResultItem`.
- Preserving both osquery-level status and the native WMI enumeration result.

The module does not define a WMI table or a user-facing SQL schema. Windows table implementations consume this support layer to translate WMI classes and properties into osquery rows.

## Architecture Overview

The module separates resource management, request execution, result conversion, and method argument construction. `WmiObjectDeleter` is deliberately small, but it is used by the request and result objects to make COM release behavior automatic.

```mermaid
flowchart TD
    Consumer["Windows Table Consumer"] --> Request["WmiRequest"]
    Request --> Locator["IWbemLocator"]
    Request --> Services["IWbemServices"]
    Request --> Enumerator["IEnumWbemClassObject"]
    Enumerator --> Result["WmiResultItem"]
    Result --> Conversion["Typed Property Conversion"]
    Consumer --> Args["WmiMethodArgs"]
    Args --> Method["WmiRequest::ExecMethod"]
    Method --> Services
    Result --> Deleter["WmiObjectDeleter"]
    Request --> Deleter
    Deleter --> Com["IUnknown::Release"]
```

### Main Types

#### WmiObjectDeleter

`osquery::impl::WmiObjectDeleter` is the core component identified for this module. It is a callable object with the following behavior:

- Accepts an `IUnknown*`.
- Checks whether the pointer is non-null.
- Calls `Release()` exactly through the COM interface when ownership is being destroyed.
- Does nothing for a null pointer.

The deleter is used as the second template argument of unique pointers holding WMI interfaces. This prevents ordinary C++ deletion from being applied to COM objects and ensures that interface references are released through the required COM lifecycle method.

#### WmiMethodArgs

`WmiMethodArgs` owns a `WmiMethodArgsMap`, defined as an unordered map from property or parameter names to Windows `VARIANT` values. It is intended for `WmiRequest::ExecMethod` calls.

The type provides:

- A default constructor.
- Move construction.
- A deleted copy constructor, preventing accidental copying of `VARIANT`-owning argument state.
- A destructor responsible for cleaning up the stored argument values.
- A templated `Put` method for adding a named method argument.
- A `GetArguments` accessor returning the argument map by const reference.

#### WmiResultItem

`WmiResultItem` is a movable wrapper around one `IWbemClassObject`. It hides the WMI object pointer and exposes typed getters rather than requiring callers to manipulate `VARIANT` values directly.

Supported extraction operations include:

- Boolean values through `GetBool`.
- Local or non-local date-time values through `GetDateTime`.
- Unsigned character values through `GetUChar`.
- Unsigned 16-bit values through `GetUnsignedShort`.
- Unsigned 32-bit values through `GetUnsignedInt32`.
- Signed and unsigned long values through `GetLong` and `GetUnsignedLong`.
- Signed and unsigned 64-bit values through `GetLongLong` and `GetUnsignedLongLong`.
- Narrow and wide strings through the two `GetString` overloads.
- Arrays of strings through `GetVectorOfStrings`.
- Arrays of long values through `GetVectorOfLongs`.
- Diagnostic type output through `PrintType`.

The object is move-only in practice: its move constructor and move assignment transfer ownership, while its internal unique pointer prevents copying.

#### WmiRequest

`WmiRequest` owns the state of a WMI query. Its private members retain the locator, services interface, and enumerator using the shared `WmiObjectDeleter`. Query results are stored as a vector of `WmiResultItem` values.

The public API provides:

- `CreateWmiRequest`, a factory returning `Expected<WmiRequest, WmiError>`.
- An optional namespace argument with the default value `ROOT\\CIMV2`.
- `results()`, which exposes the collected result items by const reference.
- `getStatus()`, which exposes the osquery `Status` associated with request processing.
- `getEnumerationResult()`, which exposes the native `HRESULT` that ended enumeration.
- `ExecMethod`, which invokes a WMI method on a result object using named arguments.

The only declared construction error is `WmiError::ConstructionError`. Detailed WMI and COM failures are represented through the returned `Status` and enumeration `HRESULT` rather than through a larger module-specific error enumeration.

## Query Lifecycle

A normal query uses the static factory to build a request. The request establishes access to the requested namespace, enumerates WMI class objects, wraps each object in a `WmiResultItem`, and retains the result collection until the consumer reads it.

```mermaid
sequenceDiagram
    participant Consumer as Windows Table Consumer
    participant Request as WmiRequest
    participant Locator as WMI Locator
    participant Services as WMI Services
    participant Enum as WMI Enumerator
    participant Item as WmiResultItem

    Consumer->>Request: CreateWmiRequest(query, namespace)
    Request->>Locator: Create WMI connection
    Locator-->>Request: IWbemServices
    Request->>Services: Execute query
    Services-->>Request: IEnumWbemClassObject
    loop Read result objects
        Request->>Enum: Request next object
        Enum-->>Request: IWbemClassObject
        Request->>Item: Wrap object with unique ownership
    end
    Enum-->>Request: Enumeration HRESULT
    Request-->>Consumer: Results, status, and enum result
```

`WBEM_S_FALSE` is documented by the API as the normal signal that all rows have been read. Consumers should inspect both `getStatus()` and `getEnumerationResult()` when distinguishing a successful completed enumeration from a request or transport failure.

## Property Conversion Flow

A `WmiResultItem` keeps the native WMI object private. Consumers request a named property and provide an output reference of the desired C++ type. Each getter returns an osquery `Status`, allowing callers to handle missing properties, incompatible types, or conversion failures without directly managing the underlying `VARIANT`.

```mermaid
flowchart LR
    Property["WMI Property Name"] --> Object["IWbemClassObject"]
    Object --> Variant["Native VARIANT Value"]
    Variant --> Getter["Typed WmiResultItem Getter"]
    Getter --> Output["C++ Output Reference"]
    Getter --> Status["osquery Status"]
    Status --> Consumer["Windows Table Consumer"]
    Output --> Consumer
```

The conversion surface is intentionally explicit. Callers select `GetString`, `GetDateTime`, or the appropriate numeric getter instead of relying on implicit conversions. For collections, the vector getters expose WMI array properties as standard C++ vectors.

## WMI Method Invocation

Some WMI classes expose methods rather than only readable properties. The method flow has three objects:

1. A `WmiResultItem` identifying the target WMI object.
2. A `WmiMethodArgs` instance containing named `VARIANT` arguments.
3. An output `WmiResultItem` receiving the method return object.

```mermaid
flowchart TD
    Target["Target WmiResultItem"] --> Execute["WmiRequest::ExecMethod"]
    Arguments["WmiMethodArgs"] --> Execute
    Execute --> Services["IWbemServices"]
    Services --> Output["Output WmiResultItem"]
    Execute --> ResultStatus["Status"]
```

`WmiMethodArgs::Put` is the intended construction path for method parameters. `GetArguments` is used internally by the method execution path or by closely related implementation code to access the named values. The move-only argument container helps keep ownership of `VARIANT` resources unambiguous while a method call is assembled.

## Resource Ownership And Cleanup

WMI interfaces derive from COM interfaces and must be released with `IUnknown::Release`. The module encodes that requirement in the unique-pointer aliases embedded in its classes:

- `WmiResultItem` owns an `IWbemClassObject`.
- `WmiRequest` owns an `IEnumWbemClassObject`.
- `WmiRequest` owns an `IWbemLocator`.
- `WmiRequest` owns an `IWbemServices`.

Each pointer uses `impl::WmiObjectDeleter`. When a pointer is replaced, moved from, or destroyed, the unique pointer invokes the deleter for the previous resource. The deleter's null check makes default-constructed and moved-from objects safe to destroy.

```mermaid
stateDiagram-v2
    [*] --> Empty
    Empty --> Owned: WMI interface acquired
    Owned --> Owned: Move ownership or replace interface
    Owned --> Released: WmiObjectDeleter calls Release
    Released --> [*]
    Empty --> [*]
```

This design keeps cleanup deterministic and local to the owning object. Callers do not need to manually release WMI interfaces after consuming query results.

## Error And Status Model

The module exposes two layers of outcome information:

- `Expected<WmiRequest, WmiError>` reports whether request object construction succeeded and identifies the declared `ConstructionError` case.
- `Status` reports osquery-level success or failure for request operations, value extraction, and method execution.
- `HRESULT` from `getEnumerationResult()` preserves the native result that terminated WMI enumeration.

A consumer should not treat a non-empty result vector as the only success criterion. It should also inspect the request status and, where relevant, the enumeration result. A query can produce zero rows as a valid result, while a failed enumeration may also produce no usable rows.

## Integration Guidance

Windows table code using Wmi Support should follow this pattern:

1. Build a WMI query string appropriate for the target WMI class.
2. Call `WmiRequest::CreateWmiRequest` with the query and, when necessary, an explicit namespace.
3. Check the returned `Expected` value before accessing the request.
4. Inspect `getStatus()` and process the result collection from `results()`.
5. For each item, call the getter matching the expected WMI property type.
6. Check each getter's `Status` before using its output value.
7. Use `WmiMethodArgs` and `ExecMethod` for WMI operations that require method invocation.
8. Allow the request, result items, and argument container to leave scope normally so their resources are released automatically.

A consumer should avoid retaining raw `IUnknown`, `IWbemServices`, or `IWbemClassObject` pointers beyond the owning wrapper's lifetime. It should also avoid assuming that every WMI provider uses identical property types; the explicit getter and status model exists to handle provider-specific data safely.

## Dependencies And Platform Boundary

The header depends on:

- C++ standard library containers and smart pointers.
- osquery system utilities through `osquery/utils/system/system.h`.
- osquery status and expected-value abstractions.
- osquery table-facing types through `osquery/core/tables.h`.
- Windows WMI and COM interfaces through `WbemIdl.h`.

The module is Windows-specific because its public and private APIs expose Windows types such as `VARIANT`, `FILETIME`, `HRESULT`, `IUnknown`, and WMI interfaces. It should therefore remain behind Windows-specific compilation and integration boundaries rather than being used by portable table code directly.

## Source Reference

The implementation and API declaration are in [`osquery/core/windows/wmi.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/core/windows/wmi.h).
