# Osquery Tables System Efi

The Osquery Tables System Efi module defines the packed data structures and classification macros used to interpret EFI device paths. Its supplied implementation is the `osquery/tables/system/efi_misc.h` header, which models a generic EFI device-path node and the hard-drive-specific node used to describe a partition.

The module is a low-level representation layer. It does not itself register an osquery table, execute SQL, access firmware, or read a block device. Code that performs those activities can use this module to walk a binary EFI device path and recognize its termination nodes and hard-drive records.

Source: [`osquery/tables/system/efi_misc.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/efi_misc.h)

## Scope And Responsibilities

The Osquery Tables System Efi module provides:

- `EFI_DEVICE_PATH_PROTOCOL`, the common header for a variable-length EFI device-path node.
- `HARDDRIVE_DEVICE_PATH`, a packed node containing partition identity, location, size, and signature metadata.
- Constants for entire-path and path-instance termination nodes.
- Macros for reading node lengths, advancing to the next node, normalizing node types, and identifying end markers.

The module does not provide:

- A public table schema or table plugin implementation.
- EFI variable access or firmware calls.
- Partition discovery, filesystem parsing, or device validation.
- Memory allocation, bounds checking, or malformed-input recovery.

Consumers are therefore responsible for ensuring that the byte buffer being parsed is available, sufficiently long, correctly aligned for the target access pattern, and encoded according to the EFI device-path format.

## Architecture Overview

The module sits between platform-specific EFI data and higher-level system-table code. The header supplies the binary layout and traversal vocabulary; a consumer supplies the buffer and decides how recognized nodes become records or diagnostics.

```mermaid
flowchart LR
    FirmwareData["EFI device-path bytes"] --> Consumer["System-table consumer"]
    Consumer --> Protocol["EFI_DEVICE_PATH_PROTOCOL"]
    Consumer --> HardDrive["HARDDRIVE_DEVICE_PATH"]
    Protocol --> Macros["Length, type, and end macros"]
    HardDrive --> Record["Partition metadata or diagnostic"]
```

No direct dependency on another module in the supplied module tree is recorded for these two core components. The broader osquery table framework may consume the header indirectly, but the provided source contains only C-compatible type and macro definitions.

## Core Components

### `EFI_DEVICE_PATH_PROTOCOL`

`EFI_DEVICE_PATH_PROTOCOL` is the common three-field header for one device-path node:

| Field | Type | Meaning |
| --- | --- | --- |
| `Type` | `uint8_t` | Device-path node type. The high bit is masked by `EfiDevicePathType`. |
| `SubType` | `uint8_t` | Type-specific subtype, including end-node subtypes. |
| `Length` | `uint8_t[2]` | Little-endian encoded length of the current node, including its header. |

The structure is declared inside `#pragma pack(push, 1)` and `#pragma pack(pop)`. This requests byte-packed layout so the fields match the serialized EFI representation rather than normal compiler alignment.

The header is also the unit used by `EfiNextDevicePathNode`, which advances by the length encoded in the current node.

### `HARDDRIVE_DEVICE_PATH`

`HARDDRIVE_DEVICE_PATH` extends `EFI_DEVICE_PATH_PROTOCOL` with partition metadata:

| Field | Type | Meaning |
| --- | --- | --- |
| `Header` | `EFI_DEVICE_PATH_PROTOCOL` | Common node type, subtype, and length. |
| `PartitionNumber` | `uint32_t` | Partition number represented by the node. |
| `PartitionStart` | `uint64_t` | Partition starting location in the device-path format's address units. |
| `PartitionSize` | `uint64_t` | Partition size in the device-path format's address units. |
| `Signature` | `uint8_t[16]` | Partition or media signature bytes. |
| `MBRType` | `uint8_t` | MBR partition/signature interpretation value. |
| `SignatureType` | `uint8_t` | Signature encoding type. |

Because the structure is packed, consumers should treat these fields as serialized data and should not assume that a pointer obtained from an arbitrary byte offset is safe on every platform. A consumer should also validate the node length before reading fields beyond `Header`.

## Constants And Classification Macros

### End-Node Constants

The header defines the following values:

| Constant | Value | Purpose |
| --- | --- | --- |
| `EFI_END_ENTIRE_DEVICE_PATH` | `0xff` | End-node type value. |
| `EFI_END_ENTIRE_DEVICE_PATH_SUBTYPE` | `0xff` | Subtype marking the end of the complete device path. |
| `EFI_END_INSTANCE_DEVICE_PATH` | `0x01` | Subtype marking the end of one path instance. |
| `EFI_END_DEVICE_PATH_LENGTH` | `sizeof(EFI_DEVICE_PATH_PROTOCOL)` | Serialized length of an end node. |

`EFI_END_ENTIRE_DEVICE_PATH` is compared after the type is normalized by `EfiDevicePathType`; the end-type test itself uses `0x7f` because the high bit of `Type` is treated as an attribute bit.

### Length And Traversal

```c
#define EfiDevicePathNodeLength(a) (((a)->Length[0]) | ((a)->Length[1] << 8))
#define EfiNextDevicePathNode(a) \
  ((EFI_DEVICE_PATH_PROTOCOL *)(((UINT8 *)(a)) + EfiDevicePathNodeLength(a)))
```

`EfiDevicePathNodeLength` reconstructs the node length from the two little-endian bytes in `Length`. `EfiNextDevicePathNode` converts the current node to a byte pointer, adds that length, and casts the result back to an `EFI_DEVICE_PATH_PROTOCOL` pointer.

These macros assume that:

- `a` points to a valid `EFI_DEVICE_PATH_PROTOCOL` object or an equivalent serialized buffer location.
- The encoded length is nonzero and stays within the containing buffer.
- The caller performs the buffer-boundary checks that the macros do not perform.

### Type And End Detection

```c
#define EfiDevicePathType(a) (((a)->Type) & 0x7f)
#define EfiIsDevicePathEndType(a) (EfiDevicePathType(a) == 0x7f)
#define EfiIsDevicePathEndSubType(a) \
  ((a)->SubType == EFI_END_ENTIRE_DEVICE_PATH_SUBTYPE)
#define EfiIsDevicePathEndInstanceSubType(a) \
  ((a)->SubType == EFI_END_INSTANCE_DEVICE_PATH)
#define EfiIsDevicePathEnd(a) \
  (EfiIsDevicePathEndType(a) && EfiIsDevicePathEndSubType(a))
#define EfiIsDevicePathEndInstance(a) \
  (EfiIsDevicePathEndType(a) && EfiIsDevicePathEndInstanceSubType(a))
```

`EfiDevicePathType` removes the high bit from `Type`. The two end predicates then combine the normalized type with the relevant subtype:

- `EfiIsDevicePathEndInstance` identifies a boundary between path instances.
- `EfiIsDevicePathEnd` identifies the final end of the complete device path.

A consumer should check the complete end condition before treating a node as a normal device-path record. An instance end is a delimiter, not necessarily the end of the whole buffer.

## Device-Path Traversal Flow

A typical consumer starts at the first node, reads its length, classifies its type, optionally interprets it as a hard-drive node, and advances until the complete end node is reached.

```mermaid
flowchart TD
    Start["Start at first device-path node"] --> Length["Read encoded node length"]
    Length --> Bounds["Validate node range"]
    Bounds --> EndType{"End node?"}
    EndType -->|"No"| Classify["Classify normalized node type"]
    Classify --> HardDriveCheck{"Hard-drive node?"}
    HardDriveCheck -->|"Yes"| Decode["Read partition fields"]
    HardDriveCheck -->|"No"| Skip["Skip unhandled node"]
    Decode --> Next["Advance by node length"]
    Skip --> Next
    Next --> Length
    EndType -->|"Yes"| End["Stop at complete path end"]
```

The flow describes how the header is intended to be used; it is not an implementation supplied by this module. In particular, the header does not define the hard-drive node type and subtype constants needed to recognize a hard-drive node. Those values must come from the consumer or another EFI specification header.

## Component Interaction

The two core structures have a containment relationship rather than an inheritance or runtime-service relationship. `HARDDRIVE_DEVICE_PATH.Header` provides the generic traversal fields, while the remaining fields provide hard-drive-specific payload data.

```mermaid
classDiagram
    class EFI_DEVICE_PATH_PROTOCOL {
        +uint8_t Type
        +uint8_t SubType
        +uint8_t Length[2]
    }
    class HARDDRIVE_DEVICE_PATH {
        +EFI_DEVICE_PATH_PROTOCOL Header
        +uint32_t PartitionNumber
        +uint64_t PartitionStart
        +uint64_t PartitionSize
        +uint8_t Signature[16]
        +uint8_t MBRType
        +uint8_t SignatureType
    }
    HARDDRIVE_DEVICE_PATH *-- EFI_DEVICE_PATH_PROTOCOL : contains header
```

The traversal macros operate on `EFI_DEVICE_PATH_PROTOCOL` pointers. Once a consumer has established that the current node is a hard-drive node and that its length is sufficient, it can interpret the same memory as `HARDDRIVE_DEVICE_PATH`.

## Data Interpretation And Safety

The header intentionally contains minimal validation. Higher-level code should apply the following safeguards before dereferencing or advancing:

1. Confirm that the buffer contains at least `sizeof(EFI_DEVICE_PATH_PROTOCOL)` bytes.
2. Decode the node length and verify that it is at least the protocol-header size.
3. Verify that the complete node lies within the buffer before calling `EfiNextDevicePathNode`.
4. Before interpreting a node as `HARDDRIVE_DEVICE_PATH`, verify that its declared length covers the complete packed structure required by the consumer.
5. Treat a zero length, an overflowing pointer calculation, or an out-of-range length as malformed input.
6. Stop at `EfiIsDevicePathEnd` and handle `EfiIsDevicePathEndInstance` according to the consumer's multi-instance policy.

These checks are especially important because the macros perform direct field access and pointer arithmetic. They do not accept a buffer length, return an error, or prevent integer or pointer overflow.

## Platform And Build Considerations

The source uses fixed-width integer types such as `uint8_t`, `uint32_t`, and `uint64_t`, so the structure declarations express the intended serialized field widths across supported targets. The packed pragmas are compiler- and build-toolchain-sensitive directives; the consuming target must preserve the expected packed layout.

The supplied module tree lists the core definitions under `osquery-tables-system-efi` and does not list platform-specific child modules for this component. The structure definitions are therefore best understood as shared EFI parsing primitives, while platform-specific acquisition and table exposure belong to consuming code.

## Testing And Verification Guidance

Tests for a consumer of this module should cover:

- A complete end node with type `0x7f` and subtype `0xff`.
- An instance end node with type `0x7f` and subtype `0x01`.
- A multi-node path where the next node begins exactly at the current node plus its encoded length.
- A hard-drive node containing known partition number, start, size, signature, MBR type, and signature type values.
- A type byte with its high bit set, confirming that `EfiDevicePathType` masks that bit.
- Truncated headers, zero-length nodes, undersized hard-drive nodes, and lengths extending beyond the input buffer.

The malformed-input cases should be tested at the consumer boundary because the header macros themselves do not report failures.

## Relationship To Osquery

Within osquery, this module belongs to the system-table area and supplies data-layout primitives rather than a standalone query surface. A table implementation that exposes EFI or boot-device information can use these definitions to decode device-path records before emitting rows through the normal osquery table framework.

The provided component list does not identify the consuming table implementation or a published schema. Consequently, this documentation does not claim column names, query constraints, operating-system availability, or runtime registration behavior for a table that is not present in the supplied source.

## Summary

The Osquery Tables System Efi module is a compact, packed representation and traversal helper for EFI device paths. `EFI_DEVICE_PATH_PROTOCOL` defines the common node header, `HARDDRIVE_DEVICE_PATH` defines partition-oriented payload data, and the accompanying constants and macros support length-based traversal and end-node detection. Safe use depends on consumers validating buffer boundaries and node lengths before applying the direct-access macros.
