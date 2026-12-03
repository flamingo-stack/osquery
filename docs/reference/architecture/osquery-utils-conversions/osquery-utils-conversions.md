# Osquery Utils Conversions

The Osquery Utils Conversions module provides platform-specific adapters for turning operating-system representations into values that osquery can consume consistently. Its current implementation is split between macOS IOKit property conversion and Windows string, error, CIM date, FILETIME, and FAT timestamp conversion.

The module is a utility layer rather than a standalone service. Callers use its conversion functions and small data structures when collecting hardware, filesystem, WMI, and system-time information. Platform-specific source files keep native framework types and rules isolated from portable osquery code.

## Scope and Platform Coverage

| Platform | Area | Primary representation converted | Core component |
| --- | --- | --- | --- |
| macOS | IOKit PCI metadata | IOKit-compatible device properties to normalized strings | `IOKitPCIProperties` |
| Windows | Text and system errors | UTF-8, UTF-16, BSTR, and Win32 error values | `utf_converter` and conversion functions |
| Windows | Time values | FILETIME, CIM datetime, little-endian timestamps, and FAT timestamps to Unix time | `tm` and time conversion functions |

The module tree identifies the following implementation files:

- `osquery/utils/conversions/darwin/iokit.h`
- `osquery/utils/conversions/windows/strings.cpp`
- `osquery/utils/conversions/windows/windows_time.cpp`

No portable, cross-platform conversion implementation is represented in the supplied component set. The conversion boundaries are deliberately aligned with the native APIs used by each operating system.

## Architecture Overview

```mermaid
flowchart TD
    Caller["Platform-specific table or collector"] --> Select{{"Platform available?"}}
    Select -->|"macOS"| IOKit["IOKit conversion helpers"]
    Select -->|"Windows"| WindowsText["Windows string conversion"]
    Select -->|"Windows"| WindowsTime["Windows time conversion"]
    IOKit --> Normalized["Normalized osquery values"]
    WindowsText --> Normalized
    WindowsTime --> Normalized
    Normalized --> Caller
```

The module has three functional areas:

1. **Darwin IOKit conversion** extracts PCI identity and driver information from CoreServices property dictionaries.
2. **Windows string conversion** bridges UTF-8 `std::string`, UTF-16 `std::wstring`, BSTR values, and formatted Win32 error messages.
3. **Windows time conversion** translates Windows-native and filesystem timestamp encodings into Unix epoch seconds.

## Darwin IOKit Conversion

### `IOKitPCIProperties`

`IOKitPCIProperties` is a value type with four normalized fields:

- `vendor_id`: the PCI vendor identifier.
- `model_id`: the device or model identifier.
- `pci_class`: the PCI class value.
- `driver`: the associated driver value.

Its explicit constructor accepts a `compatible` property string and populates these fields. The constructor is intended to hide the parsing rules for Apple IOKit compatibility data from callers that only need normalized PCI metadata.

The header also declares class-name constants for common IOKit services, including USB, PCI, platform expert, ACPI platform, platform device, and Apple ARM I/O devices. These constants provide stable names for native device matching without requiring callers to repeat framework strings.

### Property Access Helpers

`getIOKitProperty` reads a string property from a `CFMutableDictionaryRef`. `getNumIOKitProperty` reads a numeric property and returns it as a signed 64-bit integer. Both functions centralize Core Foundation dictionary access and the conversion from framework-owned values to C++ scalar values.

`idToHex` normalizes an identifier in place. Because the supplied declaration does not expose the implementation details, callers should treat it as the module’s canonical identifier-formatting operation rather than depend on an undocumented intermediate format.

### Darwin Data Flow

```mermaid
flowchart LR
    Device["IOKit device"] --> Details["Core Foundation property dictionary"]
    Details --> Text["getIOKitProperty"]
    Details --> Number["getNumIOKitProperty"]
    Compatible["compatible property"] --> PCI["IOKitPCIProperties"]
    Text --> PCI
    Number --> PCI
    PCI --> Hex["idToHex normalization"]
    Hex --> Consumer["osquery hardware row"]
```

## Windows String Conversion

### UTF-8 and UTF-16 Conversion

The internal `utf_converter` helper uses the Windows conversion APIs with UTF-8 as the narrow-string encoding:

- `from_bytes` converts a UTF-8 `std::string` to a UTF-16 `std::wstring` using `MultiByteToWideChar`.
- `to_bytes` converts a UTF-16 `std::wstring` to a UTF-8 `std::string` using `WideCharToMultiByte`.

The helper allocates a bounded working buffer based on the input length, then removes the terminating null character from the resulting C++ string. Empty inputs produce empty outputs.

The public wrappers are:

- `stringToWstring`: converts a narrow string and logs a warning if conversion raises an exception. It returns an empty wide string on failure.
- `wstringToString(const std::wstring&)`: converts a wide string to UTF-8.
- `wstringToString(const wchar_t*)`: converts a wide-character pointer, returning an empty string for a null pointer.
- `bstrToString`: treats a BSTR as a wide-character value and delegates to the wide-string conversion path.

These wrappers are useful at WMI and COM boundaries, where Windows APIs commonly expose UTF-16 or BSTR values while osquery’s data model uses C++ strings.

### CIM Datetime Conversion

`cimDatetimeToUnixtime` converts a CIM datetime string to Unix epoch seconds through the Windows `ISWbemDateTime` COM class:

1. Create the COM datetime object with `CoCreateInstance`.
2. Allocate and populate a BSTR from the input string.
3. Set the CIM datetime value.
4. Request a UTC FILETIME representation.
5. Interpret the returned value as a 64-bit FILETIME.
6. Delegate the epoch conversion to `filetimeToUnixtime`.

COM objects and BSTR allocations are released through scope guards. Initialization or conversion failures are logged and return `-1`, making failure distinguishable from a valid Unix timestamp.

### Win32 Error Formatting

`errorDwordToString` calls `FormatMessageW` with the system message table, converts the resulting UTF-16 buffer to UTF-8, and releases the system-allocated buffer with `LocalFree`. If no message is available, it logs at verbose level and returns a fallback string containing the numeric error code.

### Endian Swapping

`swapEndianess` reverses a hexadecimal byte string and then swaps each adjacent pair. This operation matches the byte-order transformation used by the Windows timestamp helpers and is exposed as a reusable string conversion utility. Callers should provide an even-length representation because the implementation accesses characters in pairs.

### Windows String Flow

```mermaid
sequenceDiagram
    participant Source as "Windows API or WMI"
    participant Convert as "Conversion helper"
    participant Native as "Windows native API"
    participant Caller as "osquery caller"

    Source->>Convert: UTF-16, BSTR, CIM datetime, or DWORD
    Convert->>Native: Convert or format native value
    Native-->>Convert: UTF-8 text, FILETIME, or message buffer
    Convert-->>Caller: Normalized string or Unix time
```

## Windows Time Conversion

### FILETIME to Unix Time

`filetimeToUnixtime` converts a Windows `FILETIME` to Unix epoch seconds by combining its high and low 32-bit fields, subtracting the Windows-to-Unix epoch offset, and dividing the remaining 100-nanosecond intervals by 10,000,000.

`longIntToUnixtime` performs the equivalent conversion for a `LARGE_INTEGER` interpreted as an unsigned 64-bit count. The two functions cover the two native representations used by Windows APIs and structures.

### Little-Endian FILETIME

`littleEndianToUnixTime` accepts a hexadecimal string containing a little-endian Windows FILETIME. It reverses the string, swaps adjacent bytes, parses the result as hexadecimal, populates a `FILETIME`, and delegates to `filetimeToUnixtime`.

Invalid hexadecimal input is converted to zero through `tryTo`. A zero result causes a warning and returns `0`, which is the function’s invalid-input sentinel. Consumers should distinguish this sentinel from a meaningful epoch value when validating source data.

### FAT Timestamp Parsing

`parseFatTime` decodes the eight-character hexadecimal FAT date and time representation:

- The first four characters encode the date.
- The final four characters encode the time.
- The date stores a year offset from 1980, a month, and a day.
- The time stores hours, minutes, and two-second increments.

The function fills a UTC `tm` value and calls `_mkgmtime`, returning Unix epoch seconds. It validates the required length before parsing and returns `0` after logging when the input is not exactly eight characters.

The supplied core component `tm` corresponds to the zero-initialized `struct tm` used as the intermediate FAT timestamp representation. It is not a public module type; it documents the native time structure at the conversion boundary.

### Windows Time Flow

```mermaid
flowchart TD
    Input["Windows or filesystem timestamp"] --> Kind{{"Timestamp encoding"}}
    Kind -->|"FILETIME"| File["filetimeToUnixtime"]
    Kind -->|"LARGE_INTEGER"| Large["longIntToUnixtime"]
    Kind -->|"Little-endian hex"| Little["littleEndianToUnixTime"]
    Kind -->|"FAT hex"| Fat["parseFatTime"]
    Kind -->|"CIM datetime"| Cim["cimDatetimeToUnixtime"]
    Cim --> File
    Little --> File
    Fat --> Epoch["Unix epoch seconds"]
    File --> Epoch
    Large --> Epoch
```

## Error and Sentinel Behavior

The conversion functions use different failure conventions based on the native API boundary:

| Function or path | Failure behavior |
| --- | --- |
| `stringToWstring` | Logs a warning and returns an empty wide string when an exception occurs |
| `wstringToString(const wchar_t*)` | Returns an empty string for a null pointer |
| `cimDatetimeToUnixtime` | Logs a warning and returns `-1` when COM setup or CIM conversion fails |
| `errorDwordToString` | Returns a fallback numeric error message when `FormatMessageW` cannot resolve the code |
| `littleEndianToUnixTime` | Logs a warning and returns `0` for an invalid or zero FILETIME value |
| `parseFatTime` | Logs a warning and returns `0` for an invalid input length |

Callers should preserve these distinctions. In particular, an empty string, `0`, and `-1` do not represent the same kind of failure.

## Integration Considerations

- Keep Darwin IOKit code behind macOS-specific compilation boundaries because it depends on CoreServices and Core Foundation types.
- Keep Windows string and time code behind Windows-specific compilation boundaries because it depends on COM, WMI, Win32 conversion APIs, `FILETIME`, `BSTR`, and `_mkgmtime`.
- Prefer the module’s wrappers at native API boundaries so logging, allocation cleanup, and encoding choices remain consistent.
- Treat timestamp input as untrusted. Validate format and length before parsing, and propagate the documented sentinel values to the caller’s error-handling policy.
- Avoid assuming that all identifiers are already formatted for display. The IOKit helpers and `idToHex` exist to normalize framework values before they are emitted in osquery results.

## Component Reference

| Source file | Component | Responsibility |
| --- | --- | --- |
| `osquery/utils/conversions/darwin/iokit.h` | `IOKitPCIProperties` | Stores normalized PCI vendor, model, class, and driver properties |
| `osquery/utils/conversions/windows/strings.cpp` | `utf_converter` | Implements UTF-8 and UTF-16 conversion used by Windows-facing wrappers |
| `osquery/utils/conversions/windows/windows_time.cpp` | `tm` intermediate | Holds decoded FAT date and time fields before UTC epoch conversion |

Together, these components form a narrow compatibility layer: native platform structures enter through framework-specific helpers, are normalized into C++ strings or Unix epoch seconds, and are then available to higher-level osquery collectors.