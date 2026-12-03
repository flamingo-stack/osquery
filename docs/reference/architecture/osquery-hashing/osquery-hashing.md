# Osquery Hashing

The Osquery Hashing module provides the common hashing primitives used to calculate MD5, SHA-1, and SHA-256 digests. It supports incremental hashing for caller-owned buffers, file-based convenience functions, and simultaneous calculation of multiple algorithms through a bitmask.

The module is defined in [`osquery/hashing/hashing.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/hashing/hashing.h). The supplied module tree identifies `osquery::MultiHashes` as the module's core component; the same header also defines the public `Hash` class, algorithm and encoding enums, and file and buffer helper functions.

## Purpose and Scope

Osquery Hashing is a low-level utility layer. It accepts bytes or filesystem paths and returns digest strings. It does not define a query table, persistence model, scheduler, logger, or network protocol. Callers decide how to obtain input data and how to consume or report the resulting digest.

The public surface has three complementary usage styles:

- **Streaming or incremental hashing:** Construct `osquery::Hash`, call `update` one or more times, and call `digest`.
- **Whole-buffer hashing:** Call `osquery::hashFromBuffer` with an algorithm, buffer, and byte count.
- **File hashing:** Call `osquery::hashFromFile` for one algorithm or `osquery::hashMultiFromFile` for several algorithms in one file pass.

## Architecture Overview

The module separates algorithm selection, digest encoding, stateful computation, and convenience input handling. The implementation details of the cryptographic backend are not included in the supplied component code, so the diagram shows the public responsibilities rather than a particular backend implementation.

```mermaid
flowchart TD
    Caller["Osquery caller"] --> Input["Buffer or file path"]
    Caller --> Selection["Hash algorithm selection"]
    Selection --> HashObject["Hash object"]
    Input --> HashObject
    HashObject --> Digest["Encoded digest"]
    Input --> FileHelper["File hashing helper"]
    Selection --> FileHelper
    FileHelper --> Digest
    FileHelper --> MultiResult["MultiHashes result"]
```

## Supported Algorithms and Encodings

### Hash Algorithms

`HashType` identifies the algorithm used by a `Hash` object or helper function:

| Algorithm | Enum value | Typical digest length in hexadecimal | Notes |
|---|---:|---:|---|
| MD5 | `HASH_TYPE_MD5` (`2`) | 32 characters | Supported for compatibility and identification use cases. |
| SHA-1 | `HASH_TYPE_SHA1` (`4`) | 40 characters | Supported for compatibility and identification use cases. |
| SHA-256 | `HASH_TYPE_SHA256` (`8`) | 64 characters | The strongest algorithm exposed by this module. |

The enum values are powers of two, which allows them to be combined into a mask for `hashMultiFromFile`. For example, the mask `HASH_TYPE_MD5 | HASH_TYPE_SHA256` requests MD5 and SHA-256 together.

### Digest Encodings

`HashEncodingType` controls how the `Hash::digest` result is rendered:

- `HASH_ENCODING_TYPE_HEX` (`2`) produces hexadecimal text.
- `HASH_ENCODING_TYPE_BASE64` (`4`) produces Base64 text.

The one-argument `Hash` constructor defaults to hexadecimal encoding. The file helpers are documented to return hexadecimal representations and therefore provide the stable format for file-oriented callers.

## Component Relationships

```mermaid
classDiagram
    class HashType {
        <<enumeration>>
        HASH_TYPE_MD5
        HASH_TYPE_SHA1
        HASH_TYPE_SHA256
    }
    class HashEncodingType {
        <<enumeration>>
        HASH_ENCODING_TYPE_HEX
        HASH_ENCODING_TYPE_BASE64
    }
    class Hash {
        -HashType algorithm_
        -HashEncodingType encoding_
        -void* ctx_
        -size_t length_
        +Hash(HashType algorithm)
        +Hash(HashType algorithm, HashEncodingType encoding)
        +void update(const void* buffer, size_t size)
        +string digest()
    }
    class MultiHashes {
        +int mask
        +string md5
        +string sha1
        +string sha256
    }
    Hash --> HashType : selects
    Hash --> HashEncodingType : renders
    Hash ..> MultiHashes : file helper returns
```

`MultiHashes` is a value-oriented result structure. Its `mask` records the requested algorithm set, while `md5`, `sha1`, and `sha256` hold the corresponding hexadecimal strings. Consumers should use the mask to determine which fields were requested rather than assuming every field is populated.

## Data Flow

### Incremental Buffer Flow

The `Hash` class is designed for input that may arrive in chunks. `update` adds bytes to the internal context without requiring the complete input to be resident in memory. `digest` finalizes the computation and returns the encoded result.

```mermaid
sequenceDiagram
    participant Caller
    participant Hash
    participant Context
    Caller->>Hash: Construct with algorithm and optional encoding
    Caller->>Hash: update(buffer chunk, size)
    Hash->>Context: Accumulate bytes
    Caller->>Hash: update(next chunk, size)
    Hash->>Context: Accumulate bytes
    Caller->>Hash: digest()
    Hash->>Context: Finalize digest
    Context-->>Hash: Digest bytes
    Hash-->>Caller: Encoded digest string
```

The class is noncopyable and supports move construction and move assignment. This prevents accidental copying of the internal hashing context while allowing ownership to be transferred when needed.

### File Flow

The file helpers abstract file input from callers. The header contract states that the helpers compute digests from file contents and return hexadecimal strings. The supplied code does not specify buffering size, file descriptor policy, error representation, or behavior for unreadable paths; those details should be confirmed in the corresponding implementation before depending on them.

```mermaid
flowchart LR
    Path["Filesystem path"] --> Open["File input"]
    Open --> Chunks["Content chunks"]
    Chunks --> One["Single algorithm context"]
    Chunks --> Many["Multiple algorithm contexts"]
    One --> OneDigest["Hex digest string"]
    Many --> Results["MultiHashes"]
```

## Public API Reference

### `Hash`

`Hash` is the stateful hashing interface.

#### Constructors

- `Hash(HashType algorithm)` selects an algorithm and initializes hexadecimal output.
- `Hash(HashType algorithm, HashEncodingType encoding)` selects both the algorithm and output encoding.
- Move construction and move assignment transfer the hashing state.

The default constructor is private, so every valid instance must identify an algorithm at construction time.

#### `update`

```cpp
void update(const void* buffer, size_t size);
```

Adds `size` bytes from the caller-controlled memory at `buffer` to the current hashing context. The buffer is used as input during the call; callers remain responsible for its lifetime and allocation.

Because the API accepts a pointer and an explicit byte count, binary data is supported and the input does not need to be null-terminated.

#### `digest`

```cpp
std::string digest();
```

Computes the final digest and returns it using the encoding selected by the constructor. The header describes this as finalizing the hash result; callers should treat the object as finalized after requesting the digest unless the implementation contract explicitly documents reuse.

### `hashFromFile`

```cpp
std::string hashFromFile(HashType hash_type, const std::string& path);
```

Computes one supported digest from the contents of `path`. The documented result is a hexadecimal string. Use this helper when one algorithm is needed and the caller does not need to manage incremental reads.

### `hashMultiFromFile`

```cpp
MultiHashes hashMultiFromFile(int mask, const std::string& path);
```

Computes multiple supported digests from one file content stream. The `mask` combines `HashType` values. The returned `MultiHashes` object contains the mask and the requested algorithm results.

```mermaid
flowchart TD
    Request["File and algorithm mask"] --> Check["Inspect algorithm bits"]
    Check --> Md5{{"MD5 requested?"}}
    Check --> Sha1{{"SHA-1 requested?"}}
    Check --> Sha256{{"SHA-256 requested?"}}
    Md5 -->|"yes"| Md5State["Update MD5 context"]
    Sha1 -->|"yes"| Sha1State["Update SHA-1 context"]
    Sha256 -->|"yes"| Sha256State["Update SHA-256 context"]
    Md5State --> Result["Populate MultiHashes"]
    Sha1State --> Result
    Sha256State --> Result
```

### `hashFromBuffer`

```cpp
std::string hashFromBuffer(HashType hash_type,
                           const void* buffer,
                           size_t size);
```

Computes a hexadecimal digest directly from a caller-provided byte buffer. It is the convenient equivalent of constructing a hexadecimal `Hash`, calling `update` once, and obtaining the digest.

## Operational Guidance

### Choosing an API

- Choose `Hash` when input is large, arrives incrementally, or requires explicit encoding selection.
- Choose `hashFromBuffer` for one already-available memory region.
- Choose `hashFromFile` for one digest of a filesystem object.
- Choose `hashMultiFromFile` when several algorithms are needed for the same file and a combined result is more convenient than separate calls.

### Handling Algorithm Masks

Use bitwise OR to combine algorithm values. Keep the mask with the result so downstream code can distinguish an intentionally unrequested field from an empty or unavailable digest.

```cpp
const int mask = HASH_TYPE_MD5 | HASH_TYPE_SHA256;
const osquery::MultiHashes hashes =
    osquery::hashMultiFromFile(mask, file_path);

if ((hashes.mask & HASH_TYPE_MD5) != 0) {
  consume_md5(hashes.md5);
}

if ((hashes.mask & HASH_TYPE_SHA256) != 0) {
  consume_sha256(hashes.sha256);
}
```

### Memory and Input Lifetime

The incremental interface avoids loading all input into memory, but the caller must provide valid memory for every `update` call. The explicit size parameter makes it suitable for arbitrary byte sequences, including embedded zero bytes.

### Security Considerations

MD5 and SHA-1 remain available for interoperability and legacy identification workflows. They should not be selected for new collision-resistant security designs when SHA-256 is acceptable. A digest verifies or identifies content only within the assumptions of the surrounding workflow; it does not encrypt the content or establish authenticity by itself.

## Platform and Build Considerations

The supplied public header contains platform-neutral declarations and uses standard C++ types. The module tree lists the Osquery Hashing component as a standalone module and does not record upstream or downstream ecosystem dependencies for it. The header includes Boost's noncopyable utility to enforce the ownership semantics of `Hash`; the concrete digest backend and platform-specific build wiring are not present in the supplied component excerpt.

When changing the module, preserve the following compatibility points:

- Keep the algorithm mask values stable because callers may persist or combine them.
- Keep hexadecimal output stable for the file helper functions.
- Preserve binary-safe buffer handling through the pointer and byte-count interface.
- Maintain noncopyable semantics unless the internal context can be copied safely.
- Ensure all supported algorithms remain available on each target platform where the module is built.

## Process Summary

```mermaid
stateDiagram-v2
    [*] --> Configured
    Configured --> Receiving: Hash constructed
    Receiving --> Receiving: update called
    Receiving --> Finalized: digest called
    Configured --> Finalized: Empty input finalized
    Finalized --> [*]
```

The Osquery Hashing module therefore provides a small, reusable boundary between byte-oriented input and consistently encoded content fingerprints. Its central abstraction is `Hash`, while `MultiHashes` packages the results of coordinated file hashing for callers that need more than one algorithm.