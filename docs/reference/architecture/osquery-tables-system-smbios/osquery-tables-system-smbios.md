# Osquery Tables System Smbios

The Osquery Tables System Smbios module provides the shared data model and parsing helpers used to expose System Management BIOS (SMBIOS) information through osquery tables. It defines the packed structures needed to interpret SMBIOS entry points and table records, maps numeric SMBIOS values to readable names, and supplies row-generation helpers for system, processor, memory, mapped-address, error-information, and OEM-string records.

The module is a cross-platform parsing layer. Platform-specific code is responsible for locating and supplying the SMBIOS byte table; this module walks the supplied data and converts recognized records into osquery `QueryData` rows.

## Module Scope

The module centers on `osquery/tables/system/smbios_utils.h` and the following core components:

- `DMIEntryPoint`, a packed description of the legacy DMI/SMBIOS table entry metadata.
- `SMBStructHeader`, a packed header shared by SMBIOS structures.
- `SMBIOSParser`, an abstract parsing base that walks an already-discovered table.
- `genSMBIOSTable`, the generic row generator for SMBIOS records.
- Specialized row generators for memory devices, memory arrays, mapped addresses, memory errors, OEM strings, and processors.
- `dmiString` and `dmiBitFieldToStr`, which decode SMBIOS string indexes and bit fields.
- Lookup maps that translate SMBIOS enumeration values into friendly text.

This module does not itself discover a table from firmware, open a device node, or define an operating-system-specific acquisition mechanism. Its parser expects the table address and size to be provided by a platform implementation.

## Architecture Overview

The runtime design separates acquisition, parsing, interpretation, and osquery output. The acquisition layer is outside the supplied utility header, while the remaining stages are provided by this module.

```mermaid
flowchart LR
    Firmware["Firmware SMBIOS Data"] --> Acquisition["Platform Table Acquisition"]
    Acquisition --> Parser["SMBIOSParser"]
    Parser --> Walker["SMBIOS Structure Walker"]
    Walker --> Header["SMBStructHeader"]
    Walker --> Generic["Generic Row Generator"]
    Walker --> Specialized["Specialized Row Generators"]
    Generic --> QueryData["osquery QueryData"]
    Specialized --> QueryData
    Lookup["SMBIOS Lookup Maps"] --> Specialized
    Lookup --> Generic
```

### Data Ownership And Boundaries

`SMBIOSParser` stores two protected parsing inputs:

- `table_data_`, a pointer to the discovered SMBIOS table bytes.
- `table_size_`, the size of that byte region.

The header states that these values must be set during parsing. The parser is therefore intentionally independent of how a platform locates firmware data. A derived implementation can establish those values and use `tables` to visit each structure.

`QueryData` is the output boundary. The generator functions receive a structure location and append normalized rows to the supplied result set rather than owning query execution or result transport.

## SMBIOS Binary Model

### Structure Header

Every SMBIOS structure begins with `SMBStructHeader`:

| Field | Type | Meaning |
| --- | --- | --- |
| `type` | `uint8_t` | Numeric SMBIOS structure type. |
| `length` | `uint8_t` | Length of the formatted portion of the structure. |
| `handle` | `uint16_t` | Firmware-assigned identifier for the structure. |

The type and length determine how the remaining formatted bytes are interpreted. The handle lets related SMBIOS structures refer to one another without requiring the parser to infer identity from position alone.

The structure is declared with packed layout. This is important because SMBIOS is a firmware-defined binary format whose fields occur at fixed byte offsets; normal compiler alignment must not be allowed to insert padding.

### DMI Entry Point

`DMIEntryPoint` describes the table-level metadata used by the legacy DMI representation:

| Field | Type | Meaning |
| --- | --- | --- |
| `anchor` | `uint8_t[5]` | Entry-point signature bytes. |
| `checksum` | `uint8_t` | Checksum byte used when validating the entry point. |
| `tableLength` | `uint16_t` | Length of the SMBIOS table. |
| `tableAddress` | `uint32_t` | Physical address of the table in the legacy representation. |
| `structureCount` | `uint16_t` | Number of structures described by the table. |
| `bcdRevision` | `uint8_t` | Revision encoded using binary-coded decimal. |

This type models the metadata needed by a platform-specific discovery implementation. The utility header does not expose a discovery function that consumes `DMIEntryPoint`; it provides the representation so acquisition and parsing code can share the same binary contract.

## Parsing Flow

The parser operates on a bounded byte region and visits structures in table order. A callback receives the structure index, its header, the formatted structure address, the address of the trailing text region when applicable, and the available size.

```mermaid
flowchart TD
    Start["Start With Discovered Table"] --> SetState["Set table_data_ And table_size_"]
    SetState --> Tables["Call SMBIOSParser::tables"]
    Tables --> ReadHeader["Read SMBStructHeader"]
    ReadHeader --> Validate["Respect Structure Length And Table Bounds"]
    Validate --> LocateText["Locate Trailing SMBIOS Strings"]
    LocateText --> Callback["Invoke Row-Generation Predicate"]
    Callback --> More{{"More Structures?"}}
    More -->|"Yes"| ReadHeader
    More -->|"No"| Results["Return QueryData Rows"]
```

The callback-oriented design keeps traversal separate from record interpretation. A caller can apply the generic generator, select a specialized generator based on `type`, or perform additional filtering while using the same table walk.

## Structure Type Dispatch

The header declares constants for the SMBIOS types handled by the specialized helpers:

| Constant | Value | Generator Or Interpretation |
| --- | ---: | --- |
| `kSMBIOSTypeBIOS` | `0` | BIOS information record category. |
| `kSMBIOSTypeSystem` | `1` | System information record category. |
| `kSMBIOSTypeBoard` | `2` | Baseboard or system-board category. |
| `kSMBIOSTypeProcessor` | `4` | Processor information; handled by `genSMBIOSProcessor`. |
| `kSMBIOSTypeOEMStrings` | `11` | OEM-defined strings; handled by `genSMBIOSOEMStrings`. |
| `kSMBIOSTypeMemoryArray` | `16` | Physical memory-array information; handled by `genSMBIOSMemoryArrays`. |
| `kSMBIOSTypeMemoryDevice` | `17` | Individual memory-device information; handled by `genSMBIOSMemoryDevices`. |
| `kSMBIOSTypeMemoryErrorInformation` | `18` | Memory error information; handled by `genSMBIOSMemoryErrorInfo`. |
| `kSMBIOSTypeMemoryArrayMappedAddress` | `19` | Memory-array address mapping; handled by `genSMBIOSMemoryArrayMappedAddresses`. |
| `kSMBIOSTypeMemoryDeviceMappedAddress` | `20` | Memory-device address mapping; handled by `genSMBIOSMemoryDeviceMappedAddresses`. |

`genSMBIOSTable` provides the generic path for a structure when no specialized record-specific interpretation is needed. The specialized functions accept the same low-level inputs but can decode fields, text indexes, and enumerations appropriate to their record type.

## Memory And Processor Interpretation

The module declares lookup maps for common SMBIOS enumeration fields. These maps allow row generators to preserve both the compact firmware representation and a human-readable interpretation where the surrounding table schema supports it.

Memory-related lookup maps include:

- `kSMBIOSMemoryFormFactorTable`
- `kSMBIOSMemoryDetailsTable`
- `kSMBIOSMemoryTypeTable`
- `kSMBIOSMemoryArrayLocationTable`
- `kSMBIOSMemoryArrayUseTable`
- `kSMBIOSMemoryArrayErrorCorrectionTypesTable`
- `kSMBIOSMemoryErrorTypeTable`
- `kSMBIOSMemoryErrorGranularityTable`
- `kSMBIOSMemoryErrorOperationTable`

The module also exposes:

- `kSMBIOSTypeDescriptions`, which gives friendly names for SMBIOS structure types.
- `kSMBIOSProcessorTypeFriendlyName`, which maps processor type identifiers represented as strings to friendly processor names.

The declarations establish the shared vocabulary. The supplied header does not include the map contents, so callers should treat the maps as the authoritative implementation-defined translation tables rather than assuming that every possible firmware value has a friendly entry.

## String Decoding

SMBIOS structures commonly use a string index in the formatted area and store the actual strings in a NUL-terminated string area after the formatted fields. `dmiString` accepts:

- `data`, a pointer to the stacked string area;
- `index`, the one-based string index from the structure; and
- `maxlen`, the maximum size of the text region.

```mermaid
flowchart LR
    Structure["Formatted SMBIOS Structure"] --> Index["String Index"]
    Strings["NUL-Terminated String Area"] --> Decoder["dmiString"]
    Index --> Decoder
    Limit["Maximum Text Length"] --> Decoder
    Decoder --> Text["Decoded std::string"]
```

The explicit maximum length is a safety boundary when walking firmware-provided bytes. A caller should pass the size of the available text region rather than an unbounded estimate.

## Bit-Field Decoding

`dmiBitFieldToStr` converts a `size_t` bit field into a string using a `std::map<uint8_t, std::string>` lookup table. This is suited to SMBIOS fields where individual bits represent independent capabilities or details, such as memory attributes.

The helper receives the complete bit-field value and a map keyed by bit position. The map-based contract allows each SMBIOS enumeration family to use its own vocabulary while sharing one formatting operation.

```mermaid
flowchart TD
    Raw["SMBIOS Bit Field"] --> Bits["Inspect Set Bit Positions"]
    Bits --> Map["Apply Family-Specific Lookup Map"]
    Map --> Joined["Build Readable Representation"]
    Joined --> Row["Store In QueryData Row"]
```

## Row Generators

The cross-platform generators provide a common output path for platform-specific table implementations:

- `genSMBIOSTable` creates a generic row from a structure header, address, and available size.
- `genSMBIOSMemoryDevices` decodes memory-device records and uses the trailing string area for indexed labels and manufacturer information.
- `genSMBIOSMemoryArrays` decodes physical memory-array records.
- `genSMBIOSMemoryArrayMappedAddresses` decodes mappings from a memory array to an address range.
- `genSMBIOSMemoryErrorInfo` decodes memory error-information records.
- `genSMBIOSMemoryDeviceMappedAddresses` decodes mappings for individual memory devices.
- `genSMBIOSOEMStrings` exposes OEM-defined strings using the record's trailing text area.
- `genSMBIOSProcessor` decodes processor records and their indexed strings.

Each generator appends to a caller-owned `QueryData` object. This allows a platform table implementation to gather rows from one or more records and return them through the normal osquery table interface.

## Component Interaction

```mermaid
sequenceDiagram
    participant Source as Platform Acquisition
    participant Parser as SMBIOSParser
    participant Walk as Structure Walker
    participant Helper as Row Generator
    participant Output as QueryData
    Source->>Parser: Provide table_data_ and table_size_
    Source->>Parser: Request table walk
    Parser->>Walk: Read next SMBStructHeader
    Walk->>Helper: Pass index, header, address, text region, and size
    Helper->>Output: Append normalized row
    Walk-->>Parser: Continue until table is exhausted
    Parser-->>Source: Return accumulated rows
```

## Safety And Robustness Considerations

SMBIOS data is external binary input, even when it originates from local firmware. Implementations using this module should:

1. Validate the entry-point signature and checksum before trusting the table metadata.
2. Keep all reads within `table_size_` and the per-structure `size` supplied to callbacks.
3. Treat `SMBStructHeader::length` as the formatted-area boundary and avoid reading optional fields from shorter structures.
4. Bound scans of the trailing string area with the provided maximum size.
5. Handle missing, empty, malformed, or unknown string indexes without assuming that firmware is well formed.
6. Preserve unknown structure types through the generic path when possible instead of silently treating them as a known type.
7. Account for packed structure alignment and avoid copying firmware bytes into an incompatible padded structure.

These safeguards are especially important because the utility functions operate on raw pointers and packed records. The header establishes the interfaces but does not itself demonstrate validation policy for every caller.

## Portability Model

The helper APIs are declared once in the `osquery::tables` namespace and are intended to be reused by platform implementations. The portability boundary is the table acquisition step:

```mermaid
flowchart TD
    Platform["Operating-System SMBIOS Discovery"] --> Bytes["Table Bytes And Size"]
    Bytes --> Shared["Shared Osquery Tables System Smbios Helpers"]
    Shared --> Rows["Portable QueryData Generation"]
    Rows --> SQL["osquery SQL Table Interface"]
```

This arrangement avoids duplicating SMBIOS structure decoding for every operating system while allowing each platform to use its native firmware or system interfaces to obtain the raw table.

## Maintenance Guidance

When extending the module:

- Add a named structure-type constant when a new record type receives specialized handling.
- Keep binary structures packed and document the corresponding SMBIOS layout.
- Add or update the appropriate lookup map for newly supported enumeration values.
- Prefer bounded helpers that accept an explicit size for all firmware-backed data.
- Keep traversal in `SMBIOSParser` separate from record-specific interpretation.
- Append through `QueryData` so platform table implementations retain a consistent output contract.
- Preserve friendly names as supplemental interpretation; do not make parsing depend on a lookup entry being present.

The authoritative implementation file described by this documentation is `osquery/tables/system/smbios_utils.h`.

## Summary

Osquery Tables System Smbios is the shared SMBIOS interpretation layer for osquery system tables. `DMIEntryPoint` models table discovery metadata, `SMBStructHeader` models each record's fixed header, `SMBIOSParser` provides bounded table traversal, and the generator and conversion helpers turn firmware records into readable `QueryData` rows. Platform code supplies the raw table; this module supplies the reusable parsing and normalization logic.