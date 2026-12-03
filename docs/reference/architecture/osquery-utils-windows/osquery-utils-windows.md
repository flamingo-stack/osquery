# Osquery Utils Windows

The Osquery Utils Windows module provides focused parsers for Windows Shell Item data. Shell Items are binary records used by Windows to describe locations and objects such as files, drives, network shares, FTP locations, Control Panel entries, compressed content, and portable-device folders. The module converts those records into usable paths, names, identifiers, GUIDs, and timestamps for higher-level osquery features.

The module is a small C++ utility surface centered on `osquery::ShellFileEntryData` and a set of type-specific parsing functions. It does not expose a service, command-line interface, database, or persistent state. Callers provide serialized Shell Item bytes and receive a value object or a decoded string.

## Module Scope

The implementation is declared in `osquery/utils/windows/shellitem.h` and belongs to the `osquery` namespace. Its public API has two broad responsibilities:

- Decode file-entry Shell Items into structured metadata.
- Decode specialized Shell Item variants into names, paths, host information, GUIDs, or other human-readable values.

The header includes the shared system utility header, `string`, and `vector`. The shared system utility dependency places this code in the Windows-specific utility layer, while the standard-library types define the module's ownership and return-value boundaries.

## Architecture Overview

```mermaid
flowchart LR
    Input["Serialized Windows Shell Item"] --> Parser["Shell Item Parser Functions"]
    Parser --> FileData["ShellFileEntryData"]
    Parser --> Text["Decoded String"]
    Parser --> TextList["Decoded String List"]
    FileData --> Consumer["Higher-Level osquery Consumer"]
    Text --> Consumer
    TextList --> Consumer
    System["osquery System Utilities"] --> Parser
```

The parser functions are independent entry points rather than a class hierarchy. A caller selects the function that matches the Shell Item type it has identified. `fileEntry` returns the richest result, while the other functions return only the representation relevant to their Shell Item variant.

## Core Data Model

### ShellFileEntryData

`ShellFileEntryData` is the structured result for a file-entry Shell Item. It contains the following fields:

| Field | Type | Meaning |
| --- | --- | --- |
| `path` | `std::string` | Parsed file or directory path. |
| `dos_created` | `long long` | DOS-format creation timestamp represented as an integer. |
| `dos_accessed` | `long long` | DOS-format access timestamp represented as an integer. |
| `dos_modified` | `long long` | DOS-format modification timestamp represented as an integer. |
| `version` | `int` | Shell Item or file-entry format version detected by the parser. |
| `extension_sig` | `std::string` | Extension signature or extension-specific identifier. |
| `identifier` | `std::string` | Parsed item identifier. |
| `mft_entry` | `long long` | Master File Table entry number when present. |
| `mft_sequence` | `int` | Master File Table sequence value when present. |
| `string_size` | `int` | Size of the embedded string portion used by the parser. |

The structure is an aggregate with public fields and no declared constructor or validation method. Consumers should therefore treat values as parser output and account for fields that may be unavailable in a particular Shell Item encoding.

## Parser API

### File Entry Parsing

`fileEntry(const std::string& shell_data)` parses a file-entry Shell Item and returns `ShellFileEntryData`. It is the primary structured parser in the module. In addition to a path, it can expose DOS timestamps, format information, extension data, identifiers, and NTFS MFT metadata.

The function's input is a byte-bearing `std::string`, not necessarily user-readable text. Callers should preserve the original byte sequence and avoid text normalization before invoking the parser.

### Property Store Parsing

`propertyStore(const std::string& shell_data, const std::vector<size_t>& wps_list)` parses Windows Property List data. The additional `wps_list` argument supplies the positions or offsets of Windows property-store entries to inspect. The function returns either a property-list GUID name or a GUID value as a string.

### Location And Namespace Parsers

The following functions decode specialized Shell Item forms into names or location values:

| Function | Result |
| --- | --- |
| `networkShareItem` | Network share name. |
| `zipContentItem` | Name of content inside a ZIP location. |
| `rootFolderItem` | Root folder name. |
| `driveLetterItem` | Drive name or drive-letter representation. |
| `controlPanelCategoryItem` | Control Panel category name. |
| `controlPanelItem` | Control Panel item name. |
| `propertyViewDrive` | Drive name from a user-property view record. |
| `mtpDevice` | Media Transfer Protocol device name. |
| `mtpFolder` | MTP folder name. |
| `mtpRoot` | MTP root name. |

These functions have the same input convention: the caller supplies the serialized Shell Item and receives a decoded `std::string`.

### Network And Variable Parsers

`ftpItem(const std::string& shell_data)` parses an FTP Shell Item and returns a `std::vector<std::string>`. The list form allows the parser to preserve multiple FTP-related values when a record contains more than one logical component, such as a host or path element.

`variableFtp(const std::string& shell_data)` parses variable FTP data and returns an FTP string. `variableGuid(const std::string& shell_data)` parses a variable GUID record and returns either its symbolic GUID name or the GUID itself.

### GUID Parsing

`guidParse(const std::string& guid_little)` converts little-endian GUID bytes into a correctly ordered GUID string. This helper isolates byte-order conversion from the Shell Item-specific parsers and can be used when a record stores GUID components in Windows little-endian layout.

## Data Flow

```mermaid
flowchart TD
    Bytes["Shell Item Bytes"] --> Identify["Identify Shell Item Variant"]
    Identify --> File["File Entry"]
    Identify --> Property["Property Store"]
    Identify --> Location["Location or Namespace Item"]
    Identify --> Network["FTP or Variable Network Item"]
    Identify --> Device["MTP Device or Folder"]
    File --> FileParser["fileEntry"]
    Property --> PropertyParser["propertyStore"]
    Location --> LocationParser["Specialized Location Parser"]
    Network --> NetworkParser["ftpItem, variableFtp, or variableGuid"]
    Device --> DeviceParser["mtpDevice, mtpFolder, or mtpRoot"]
    FileParser --> Record["ShellFileEntryData"]
    PropertyParser --> Value["Property GUID String"]
    LocationParser --> Name["Decoded Name"]
    NetworkParser --> NetworkValue["Decoded Network Value"]
    DeviceParser --> DeviceValue["Decoded Device Value"]
```

The header does not define the variant-detection policy. That responsibility belongs to the caller or to the implementation behind the declarations. Once a variant is known, the caller selects the corresponding parser and interprets the returned value.

## Component Interaction

```mermaid
sequenceDiagram
    participant Caller as "osquery Consumer"
    participant Parser as "Windows Shell Item Utility"
    participant Result as "Decoded Result"
    Caller->>Parser: Provide serialized Shell Item bytes
    Parser->>Parser: Read variant-specific fields
    Parser->>Parser: Normalize strings, identifiers, or GUID byte order
    Parser-->>Caller: Return structured data or decoded text
    Caller->>Result: Use value in a higher-level operation
```

The parser is synchronous from the API perspective. No callback, thread, handle, or lifetime-management object appears in the public declarations. Return-by-value results also keep the parsed output independent from the input buffer after the call returns.

## Processing Responsibilities

### Binary Field Interpretation

Shell Items are binary records with variant-specific layouts. The parser must interpret byte offsets, lengths, and encoded values according to the selected record type. This is especially important for `fileEntry`, which combines path data, DOS timestamps, extension information, and optional NTFS metadata.

### String Extraction

Several parsers return names extracted from records rather than the complete record. The API distinguishes a single string from a list of strings: ordinary item parsers return `std::string`, while `ftpItem` returns `std::vector<std::string>` to preserve multiple decoded values.

### Windows Identifier Normalization

`guidParse` handles the byte ordering needed to render little-endian GUID data in conventional order. `propertyStore` and `variableGuid` build on the same conceptual concern by returning a property or variable GUID name when one is known, or a GUID value when a symbolic name is not available.

### Optional Metadata

Not every Shell Item necessarily carries every field represented by `ShellFileEntryData`. Consumers should distinguish a valid zero or empty value from unavailable metadata according to the parser's implementation contract and the source record's version.

## Process Flows

### File Entry Processing

```mermaid
flowchart TD
    Start["Receive File Shell Item"] --> ReadHeader["Read Entry Header"]
    ReadHeader --> ReadPath["Extract Path and Embedded String"]
    ReadPath --> ReadTime["Decode DOS Timestamps"]
    ReadTime --> ReadIdentity["Read Version, Signature, and Identifier"]
    ReadIdentity --> ReadMft["Read MFT Entry and Sequence When Present"]
    ReadMft --> Build["Build ShellFileEntryData"]
    Build --> Return["Return Structured Result"]
```

### GUID Processing

```mermaid
flowchart LR
    LittleEndian["Little-Endian GUID Bytes"] --> Reorder["Reorder GUID Components"]
    Reorder --> Format["Format Conventional GUID String"]
    Format --> GuidResult["Return GUID Value"]
```

### Specialized Item Processing

```mermaid
flowchart TD
    Specialized["Specialized Shell Item"] --> Share["Network Share"]
    Specialized --> Archive["ZIP Content"]
    Specialized --> Drive["Drive or Root Folder"]
    Specialized --> Control["Control Panel"]
    Specialized --> Ftp["FTP"]
    Specialized --> Portable["MTP Device or Folder"]
    Share --> StringResult["Return Decoded String"]
    Archive --> StringResult
    Drive --> StringResult
    Control --> StringResult
    Ftp --> FtpResult["Return FTP String or String List"]
    Portable --> StringResult
```

## Error And Boundary Considerations

The declarations return values directly and do not expose an error object, status code, or exception contract. This means callers should treat empty strings, empty vectors, and default-like fields as possible indications of an unrecognized, incomplete, or unsupported record, unless the implementation documents a stronger guarantee elsewhere.

Important input boundaries include:

- Empty input strings.
- Truncated records whose declared lengths exceed the available bytes.
- Unsupported Shell Item versions.
- Invalid or incomplete GUID data.
- Records containing optional fields that are absent.
- Encoded text that cannot be converted to the expected string representation.

Because the API accepts raw byte sequences through `std::string`, callers should validate record boundaries before dispatching when they control the containing stream. Parsers should not be assumed to support arbitrary concatenated records unless the implementation explicitly provides that behavior.

## Integration With Osquery

Osquery Utils Windows is a foundational Windows utility module. It is intended to be consumed by higher-level Windows functionality that needs to inspect Shell Item records, such as artifact, shortcut, recent-item, or forensic-style table implementations. The module itself does not register an osquery table and does not define SQL columns.

Its output can be used by a higher-level component to:

- Report a recovered path or drive.
- Associate an item with a network share, FTP host, or portable device.
- Expose Control Panel or ZIP namespace information.
- Normalize GUID values for comparison and display.
- Preserve file-entry timestamps and NTFS identifiers.

The module therefore separates binary-format knowledge from query-table or collection logic. Consumers can focus on row construction and filtering while this utility handles Shell Item decoding.

## Platform And Build Characteristics

The module is Windows-specific by namespace and purpose, although the declaration uses portable C++ standard-library types. Its platform behavior depends on the implementation of the corresponding Windows utility source and the shared system utility header.

The public interface has no configuration flags, environment variables, files, network connections, or external runtime services. It is suitable for use in code paths that need deterministic parsing of an already acquired Shell Item buffer.

## Maintenance Guidance

When extending this module:

1. Keep new parsers narrowly scoped to one Shell Item variant.
2. Preserve the raw-byte input convention for binary records.
3. Return a structured type when a format contains multiple independent fields; use a string only when the result is inherently a single decoded value.
4. Keep GUID byte-order normalization centralized in `guidParse` or an equivalent shared helper.
5. Document version-specific fields and optional metadata in the result contract.
6. Add boundary coverage for empty, truncated, malformed, and versioned records.
7. Avoid moving consumer-specific row or SQL logic into this utility layer.

## Summary

Osquery Utils Windows provides the Shell Item decoding boundary for Windows-specific osquery code. `ShellFileEntryData` captures rich file-entry metadata, while the accompanying functions decode property stores, namespace locations, network records, GUIDs, and MTP objects. Together, these APIs turn opaque Windows Shell Item bytes into stable C++ values that higher-level osquery components can inspect, normalize, and report.
