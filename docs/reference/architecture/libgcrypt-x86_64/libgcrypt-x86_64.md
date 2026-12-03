# Libgcrypt X86 64

The Libgcrypt X86 64 module is the generated Libgcrypt 1.8.1 public interface bundled for the x86_64 build of osquery. It is represented by `libraries/cmake/source/libgcrypt/generated/x86_64/src/gcrypt.h` and exposes the data types, opaque handles, constants, and function contracts used for cryptographic operations.

This module is an interface layer rather than an implementation. The header describes how callers create and release cryptographic objects, pass data between operations, select algorithms, handle errors, and request secure-memory behavior. The same interface covers symmetric encryption, public-key cryptography, hashing, message authentication, key derivation, random generation, prime generation, elliptic-curve operations, and library control.

## Module Scope

The Libgcrypt X86 64 module provides the following capabilities:

- Version and operational control through `gcry_check_version` and `gcry_control`.
- Common error construction, decoding, string conversion, and system-error mapping.
- S-expression construction and traversal for public-key parameters and results.
- Multi-precision integer and elliptic-curve point management.
- Symmetric ciphers, including block, stream, AEAD, and authenticated modes.
- Message digests and HMAC-style hashing.
- MAC algorithms such as HMAC, CMAC, GMAC, and Poly1305 variants.
- Password-based key derivation through S2K, PBKDF, and scrypt algorithms.
- Cryptographically strong random bytes, nonces, random MPIs, and prime generation.
- Custom allocation, logging, progress, fatal-error, and out-of-memory handlers.

The generated interface declares `GCRYPT_VERSION` as `1.8.1` and `GCRYPT_VERSION_NUMBER` as `0x010801`. Consumers should use `gcry_check_version` at runtime when they need to verify that the loaded library is compatible with the headers.

## Architecture Overview

The module is organized around opaque objects and lifecycle-based APIs. Callers allocate a handle, configure it, feed it data, read results, and release it. The header keeps most internal structures private while exposing enough state for the message-digest buffering macros.

```mermaid
flowchart TD
    Caller["osquery or library caller"] --> Control["Version and control API"]
    Caller --> DataModel["S-expressions and MPI data model"]
    Caller --> Symmetric["Cipher and MAC handles"]
    Caller --> Digest["Message-digest handles"]
    Caller --> Random["Random and prime services"]
    DataModel --> PublicKey["Public-key operations"]
    DataModel --> Elliptic["Elliptic-curve contexts"]
    Symmetric --> CipherEngine["Cipher implementation"]
    Digest --> HashEngine["Hash and HMAC implementation"]
    Random --> KeyMaterial["Keys, nonces, and prime material"]
    Control --> Errors["gcry_error_t and gpg-error compatibility"]
    CipherEngine --> Errors
    HashEngine --> Errors
    PublicKey --> Errors
    Random --> Errors
```

## Generated Artifact And Platform Role

The artifact is generated under the x86_64-specific Libgcrypt path. Its declarations are selected for the platform by the surrounding CMake build, while the public API remains largely architecture-neutral. The x86_64 specialization matters because the compiled library and its ABI must agree with the generated declarations and with the platform headers included by the file.

The header includes standard allocation, variadic, string, socket, time, and system-type declarations. It also includes `gpg-error.h` and aliases the relevant error types as `gcry_error_t`, `gcry_err_code_t`, and `gcry_err_source_t`. The repository ecosystem snapshot records no upstream package dependency for this module; the `gpg-error.h` include is therefore documented here as a source-level interface requirement, not as a separately recorded ecosystem edge.

```mermaid
flowchart LR
    Build["x86_64 CMake build"] --> Header["Generated gcrypt.h"]
    Header --> ABI["x86_64 Libgcrypt ABI"]
    Header --> ErrorHeader["gpg-error.h declarations"]
    ABI --> Consumers["Compiled osquery consumers"]
    Consumers --> Handles["Opaque cryptographic handles"]
```

## Core Data Types

### Context And Integer Types

`gcry_context` is a generic context object used by operations that need algorithm-specific state, especially elliptic-curve operations. `gcry_ctx_t` is its opaque pointer handle.

`gcry_mpi` represents a multi-precision integer. `gcry_mpi_t` is used for RSA, DSA, Elgamal, ECC, prime-generation, modular arithmetic, and other large-number operations. `gcry_mpi_point` represents a projective elliptic-curve point and is accessed through `gcry_mpi_point_t`.

MPI values can be created in normal or secure memory, copied, compared, shifted, serialized, and combined through arithmetic or modular operations. MPI flags distinguish secure, opaque, immutable, constant, and user-defined states. Opaque MPIs are intended for storage and release or for explicit opaque-value access, not general arithmetic.

### S-Expressions

`gcry_sexp` is the structured representation used by Libgcrypt public-key APIs. `gcry_sexp_t` is an opaque handle for an S-expression containing key parameters, data, signatures, and operation results.

The API supports canonical, base64, advanced, and default formats. Callers can build expressions, scan encoded data, append or prepend lists, find tokens, access list elements, extract strings or buffers, and convert selected values into MPIs. Returned S-expression objects and allocated extracted values have explicit release responsibilities.

### Cipher, Digest, And MAC Handles

The following handles represent mutable operation state:

- `gcry_cipher_handle`, exposed as `gcry_cipher_hd_t`, stores symmetric cipher state.
- `gcry_md_handle`, exposed as `gcry_md_hd_t`, stores digest state and a small buffered input area. Its visible fields reference `gcry_md_context`, track buffer position and size, and hold the buffer storage.
- `gcry_mac_handle`, exposed as `gcry_mac_hd_t`, stores MAC state.

These handles are intentionally used through lifecycle functions rather than direct field access. Secure flags request secure allocation for sensitive state and buffers.

### Buffer And Thread Compatibility Types

`gcry_buffer_t` describes a scatter-gather buffer using `size`, `off`, `len`, and `data`. It is used by multi-buffer hashing and S-expression parameter extraction.

`gcry_thread_cbs` remains in the interface for source compatibility. The header states that thread callbacks are no longer used by Libgcrypt since version 1.6. Its `option` field retains the historical thread model and version encoding.

## Error Model And Control Plane

Libgcrypt error values are compatible with libgpg-error. The inline helpers `gcry_err_make`, `gcry_error`, `gcry_err_code`, and `gcry_err_source` construct or inspect errors. Conversion helpers map between system `errno` values and Libgcrypt error codes.

`gcry_control` is the central control plane. Its command set includes reset and finalization, algorithm availability checks, secure-memory initialization, random-pool configuration, verbosity and debugging, FIPS-mode queries, self-tests, hardware-feature disabling, preferred RNG selection, and initialization-state queries.

```mermaid
flowchart TD
    Operation["Cryptographic operation"] --> Result["gcry_error_t result"]
    Result --> Success["Successful output"]
    Result --> Decode["gcry_err_code and gcry_err_source"]
    Decode --> Text["gcry_strerror and gcry_strsource"]
    Decode --> Errno["System errno mapping"]
    ControlCall["gcry_control command"] --> Runtime["Library state or policy"]
    Runtime --> Operation
```

## S-Expression And Public-Key Flow

Public-key operations use S-expressions as the common interchange format. A caller constructs or scans key parameters, supplies data and a key expression to the operation, and receives a newly created expression containing ciphertext, plaintext, signature, or generated key material.

Supported public-key algorithm identifiers include RSA, DSA, ECC, Elgamal, and externally named ECDSA, ECDH, and EdDSA variants. The interface also exposes key-usage flags for signing, encryption, certification, and authentication.

```mermaid
sequenceDiagram
    participant Caller
    participant Sexp as S-expression API
    participant PK as Public-key API
    Caller->>Sexp: Build or scan key and data expressions
    Sexp-->>Caller: gcry_sexp_t objects
    Caller->>PK: Encrypt, decrypt, sign, verify, or generate
    PK-->>Caller: Result expression or error
    Caller->>Sexp: Extract data, MPI values, or strings
    Caller->>Sexp: Release expressions and extracted values
```

## Multi-Precision And Elliptic-Curve Operations

MPI operations follow an explicit ownership model. `gcry_mpi_new` and `gcry_mpi_snew` allocate values, while `gcry_mpi_release` frees them. Copy and snatch operations distinguish copying a value from transferring ownership. Serialization functions scan or print standard, PGP, SSH, hexadecimal, unsigned, and opaque formats.

Arithmetic includes addition, subtraction, multiplication, division, modulus, modular exponentiation, greatest-common-divisor calculation, and modular inversion. Bit and shift operations support low-level key and parameter manipulation.

Elliptic-curve operations use a `gcry_ctx_t` configured from key parameters or a curve name. Named MPIs and points can be read or written, points can be encoded or decoded, affine coordinates can be extracted, and point doubling, addition, subtraction, scalar multiplication, and curve-membership checks are available.

```mermaid
flowchart TD
    Params["Curve name or key parameters"] --> Context["gcry_mpi_ec_new"]
    Context --> Point["MPI points and coordinates"]
    Context --> Scalar["MPI scalar"]
    Point --> Arithmetic["EC point arithmetic"]
    Scalar --> Arithmetic
    Arithmetic --> Validation["Curve-point validation"]
    Arithmetic --> PublicResult["Public-key context or S-expression"]
```

## Symmetric Cipher Processing

A cipher operation begins with `gcry_cipher_open`, which selects an algorithm, mode, and flags. The caller then supplies a key and, where applicable, an initialization vector or counter. Data is processed through `gcry_cipher_encrypt` or `gcry_cipher_decrypt`.

The interface includes classic block and stream modes as well as CTR, AES-WRAP, CCM, GCM, Poly1305, OCB, CFB8, and XTS. AEAD operations accept additional authenticated data and provide tag retrieval and verification. Control macros provide reset, finalization, CFB synchronization, CBC ciphertext stealing, and CBC-MAC configuration.

```mermaid
flowchart TD
    Open["gcry_cipher_open"] --> Configure["Set key, IV, or counter"]
    Configure --> Input["Plaintext or ciphertext"]
    Input --> Transform["Encrypt or decrypt"]
    Transform --> Aead{{"AEAD mode?"}}
    Aead -->|"No"| Output["Ciphertext or plaintext"]
    Aead -->|"Yes"| Auth["Authenticate data and get or check tag"]
    Auth --> Output
    Output --> Close["gcry_cipher_close"]
```

## Message Digests And MACs

Digest state is created with `gcry_md_open`, optionally enabling multiple algorithms with `gcry_md_enable`. Data is supplied incrementally with `gcry_md_write`, then read with `gcry_md_read`. The API also offers one-shot hashing through `gcry_md_hash_buffer` and scatter-gather hashing through `gcry_md_hash_buffers` with `gcry_buffer_t` descriptors.

Digest algorithms include SHA-1 and the SHA-2, SHA-3, SHAKE, BLAKE2, RIPEMD, Tiger, Whirlpool, GOST, CRC, and legacy families declared by the header. HMAC behavior is selected with `GCRY_MD_FLAG_HMAC` and configured with `gcry_md_setkey`.

MAC handles provide a parallel lifecycle through `gcry_mac_open`, `gcry_mac_setkey`, `gcry_mac_setiv`, `gcry_mac_write`, `gcry_mac_read`, and `gcry_mac_verify`. The declared MAC families include HMAC, CMAC, GMAC, and Poly1305 combinations.

## Key Derivation, Randomness, And Prime Generation

`gcry_kdf_derive` derives key material from a passphrase, salt, iteration count, and requested output size. Declared algorithms include simple S2K, salted and iterated-salted S2K, PBKDF1, PBKDF2, and scrypt.

Random APIs distinguish weak, strong, and very strong random levels. Callers can fill caller-owned buffers, request allocated normal or secure-memory buffers, create nonces, add external entropy, poll quickly, or randomize an MPI. The header identifies standard, FIPS, and system RNG types.

Prime-generation APIs can generate primes, return factors, find group generators, and validate primality. A callback can inspect candidate-prime stages and accept or reject candidates. Secret and special-factor flags influence generation behavior.

```mermaid
flowchart LR
    Passphrase["Passphrase and salt"] --> KDF["Key derivation"]
    RandomInput["System or external entropy"] --> RNG["Random generator"]
    RNG --> KDF
    RNG --> MPI["Random MPI"]
    RNG --> Prime["Prime generation"]
    KDF --> Key["Derived key material"]
    Prime --> Group["Prime factors and group generator"]
```

## Memory, Logging, And Integration Hooks

Libgcrypt owns memory returned by functions such as `gcry_malloc`, `gcry_strdup`, random-byte allocation, S-expression extraction, and MPI serialization. The interface explicitly requires callers to use `gcry_free` for Libgcrypt-allocated memory. Secure allocation functions provide a separate path for sensitive material, and `gcry_is_secure` checks whether an address belongs to secure memory.

Applications can register allocation, secure-memory checking, reallocation, free, out-of-memory, fatal-error, logging, gettext, and progress handlers. Logging helpers support formatted messages, hexadecimal buffers, MPIs, points, and S-expressions. These hooks allow embedding code to integrate Libgcrypt with its own diagnostics and resource policies.

## Lifecycle And Ownership Rules

The principal lifecycle pattern is:

1. Verify the library version with `gcry_check_version` when compatibility must be explicit.
2. Configure global policy and handlers before starting sensitive operations.
3. Allocate the relevant handle or data object.
4. Configure algorithms, keys, initialization values, flags, and contexts.
5. Process input and check every returned error value.
6. Read or copy outputs before releasing the owning object.
7. Release handles, MPIs, S-expressions, contexts, buffers, and arrays with the matching Libgcrypt release function.

```mermaid
stateDiagram-v2
    [*] --> Uninitialized
    Uninitialized --> Ready: "Version check and setup"
    Ready --> Configured: "Open handle and set parameters"
    Configured --> Processing: "Write or transform data"
    Processing --> Processing: "Continue operation"
    Processing --> Completed: "Read result or verify tag"
    Completed --> Released: "Close or release object"
    Configured --> Released: "Abort and release"
    Released --> [*]
```

## Security Considerations

The interface exposes secure-memory flags for MPIs, cipher handles, digest handles, MAC handles, and random allocations. These facilities should be selected when key material or other secret values require Libgcrypt's secure-memory handling. Callers must still avoid logging secret values and must release sensitive objects promptly.

Algorithm availability is runtime-dependent. The `gcry_*_test_algo` macros query the relevant algorithm-information function and should be used before relying on optional algorithms. FIPS mode and initialization state are controlled through `gcry_control`; applications should not infer policy from an algorithm identifier alone.

Opaque MPIs, borrowed S-expression data pointers, and buffers returned from accessors have special ownership rules. In particular, pointers returned by `gcry_sexp_nth_data` remain owned by the S-expression and become invalid when the expression is modified or released. Callers should copy data when it must outlive the source object.

## Maintenance Notes

The file is a generated Libgcrypt header, so changes should normally be made in the generation inputs or build configuration rather than by editing the generated x86_64 artifact directly. Any regeneration must preserve agreement between the header version, linked library, platform ABI, and the corresponding generated artifacts for other architectures.

The core component inventory for this module is the set of public and opaque types declared in this header: `gcry_buffer_t`, `gcry_cipher_handle`, `gcry_context`, `gcry_mac_handle`, `gcry_md_context`, `gcry_md_handle`, `gcry_mpi`, `gcry_mpi_point`, `gcry_sexp`, and `gcry_thread_cbs`. Together, they define the state and data boundaries through which the Libgcrypt X86 64 interface exposes cryptographic functionality to its consumers.
