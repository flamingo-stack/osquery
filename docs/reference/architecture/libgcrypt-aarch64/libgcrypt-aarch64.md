# Libgcrypt Aarch64

The Libgcrypt Aarch64 module provides the generated Libgcrypt 1.8.1 public interface used by the Aarch64 build of osquery. It is a C ABI boundary for cryptographic operations, exposing opaque handles and data types for symmetric encryption, public-key cryptography, message digests, message authentication codes, key derivation, random generation, prime generation, multi-precision arithmetic, and elliptic-curve operations.

The module is a platform-specific generated header rather than an osquery service or table implementation. Its primary responsibility is to make the Libgcrypt API available to Aarch64 compilation units with the correct platform includes, typedefs, constants, function declarations, compatibility macros, and memory-management contracts.

## Module Scope

The Libgcrypt Aarch64 interface is defined in [`libraries/cmake/source/libgcrypt/generated/aarch64/src/gcrypt.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/libgcrypt/generated/aarch64/src/gcrypt.h). The header identifies itself as version `1.8.1` and uses GNU Lesser General Public License compatibility text inherited from Libgcrypt.

The module contains declarations and inline wrappers. The cryptographic implementations are supplied by the linked Libgcrypt library; this header does not itself implement encryption, hashing, key generation, or random-number algorithms.

## Architecture Overview

The interface groups cryptographic state into opaque handles. Callers create a handle, configure it, process data, retrieve results, and release it. Multi-precision integers, points, contexts, and S-expressions follow the same ownership-oriented pattern.

```mermaid
flowchart TD
    Consumer["Aarch64 osquery consumer"] --> Header["Generated gcrypt.h interface"]
    Header --> Error["Error and version compatibility"]
    Header --> SExpression["S-expression management"]
    Header --> MPI["Multi-precision integers and EC"]
    Header --> Cipher["Symmetric cipher handles"]
    Header --> Digest["Message digest handles"]
    Header --> Mac["MAC handles"]
    Header --> PK["Public-key operations"]
    Header --> KDF["Key derivation"]
    Header --> Random["Random and prime generation"]
    Header --> Memory["Memory, logging, and callbacks"]
    Error --> Library["Linked Libgcrypt implementation"]
    SExpression --> Library
    MPI --> Library
    Cipher --> Library
    Digest --> Library
    Mac --> Library
    PK --> Library
    KDF --> Library
    Random --> Library
    Memory --> Library
```

## Platform Integration

The Aarch64 header includes standard C headers, `gpg-error.h`, and POSIX socket and time headers when building outside Windows. It defines `gcry_socklen_t` from `socklen_t` and maps Libgcrypt error types to the corresponding libgpg-error types.

The public declarations are wrapped in `extern "C"` when included from C++, preserving C linkage for the library ABI. Compiler attributes are enabled when supported by GNU-compatible compilers, including annotations for deprecated declarations, pure functions, allocation functions, printf-like functions, and sentinel arguments.

```mermaid
flowchart LR
    Build["Aarch64 build"] --> Include["Include gcrypt.h"]
    Include --> Platform["Select platform headers"]
    Platform --> Types["Declare ABI types and handles"]
    Types --> Constants["Expose algorithm and control constants"]
    Constants --> Calls["Compile calls against Libgcrypt"]
    Calls --> Runtime["Resolve symbols in linked library"]
```

The header records `GCRYPT_VERSION` as `1.8.1` and `GCRYPT_VERSION_NUMBER` as `0x010801`. Consumers should use `gcry_check_version()` at runtime when they need to verify that the loaded library satisfies a required version.

## Core Data Types

### Generic Contexts

`gcry_context` is represented through `gcry_ctx_t`, an opaque pointer used by operations such as elliptic-curve setup and MAC construction. Contexts are released with `gcry_ctx_release()`.

### Multi-Precision Integers

`gcry_mpi` and `gcry_mpi_t` represent arbitrary-size integers. The API supports:

- Allocation, copying, assignment, swapping, and release.
- Signedness checks and absolute-value or negation operations.
- Comparison, addition, subtraction, multiplication, division, modular arithmetic, greatest-common-divisor calculation, and modular inversion.
- Bit inspection and mutation, shifts, and modular exponentiation.
- Conversion between internal values and standard, PGP, SSH, hexadecimal, unsigned, and opaque external formats.
- Secure-memory allocation through `gcry_mpi_snew()` and `GCRYMPI_FLAG_SECURE`.

The `gcry_mpi_point` type models projective elliptic-curve coordinates. Point operations include coordinate access, assignment, copying, point addition, subtraction, doubling, scalar multiplication, affine conversion, and curve-membership checks.

### Scatter-Gather Buffers

`gcry_buffer_t` describes a data segment with `size`, `off`, `len`, and `data` fields. It is used by multi-buffer hashing and by S-expression parameter extraction when callers request buffer-descriptor mode.

### S-Expressions

`gcry_sexp` and `gcry_sexp_t` represent structured cryptographic values, including public and private keys, parameters, signatures, and encrypted data. The API supports canonical, base64, advanced, and default formats. Callers can build, scan, print, search, navigate, extract, append, prepend, and release S-expressions.

S-expression data access has distinct ownership semantics:

- `gcry_sexp_nth_data()` returns a pointer owned by the S-expression and valid only while the source remains unchanged and alive.
- `gcry_sexp_nth_buffer()` allocates a copy that the caller must release with `gcry_free()`.
- `gcry_sexp_nth_string()` returns a converted string that the caller must release with `gcry_free()`.
- `gcry_sexp_nth_mpi()` returns an MPI that the caller must release with `gcry_mpi_release()`.

## Error Handling and Control

Libgcrypt uses `gcry_error_t`, which aliases `gpg_error_t`. The inline helpers `gcry_error()`, `gcry_err_make()`, `gcry_err_code()`, and `gcry_err_source()` provide construction and inspection of error values. String conversion is available through `gcry_strerror()` and `gcry_strsource()`.

`gcry_control()` is a global dispatcher for library configuration and lifecycle operations. Its command set includes secure-memory initialization, random-pool control, algorithm enablement, FIPS-mode queries, debugging, initialization state, CBC and AEAD configuration, hardware-feature control, and system-call reinitialization.

Most operational functions return a `gcry_error_t` or `gpg_error_t`. Callers should check those values before using output handles or buffers. Functions that return pointers or handles can signal failure with `NULL`, while query functions commonly return zero for an unknown algorithm or unavailable feature.

## Symmetric Cipher Operations

The symmetric cipher API uses `gcry_cipher_hd_t`, an opaque `gcry_cipher_handle` pointer. Supported identifiers include AES variants, Twofish, Serpent, Camellia, Salsa20, ChaCha20, and compatibility algorithms such as 3DES and Blowfish.

Supported modes include ECB, CFB, CBC, stream, OFB, CTR, AES-WRAP, CCM, GCM, Poly1305, OCB, CFB8, and XTS. Secure allocation, CFB synchronization, CBC ciphertext stealing, and CBC-MAC behavior are selected with cipher flags.

```mermaid
sequenceDiagram
    participant Caller as Aarch64 consumer
    participant Cipher as Cipher handle
    participant Gcrypt as Libgcrypt
    Caller->>Gcrypt: gcry_cipher_open algorithm, mode, flags
    Gcrypt-->>Caller: Handle or error
    Caller->>Cipher: gcry_cipher_setkey
    Caller->>Cipher: gcry_cipher_setiv or gcry_cipher_setctr
    Caller->>Cipher: gcry_cipher_authenticate for AEAD data
    Caller->>Cipher: gcry_cipher_encrypt or gcry_cipher_decrypt
    Caller->>Cipher: gcry_cipher_gettag or gcry_cipher_checktag
    Caller->>Gcrypt: gcry_cipher_close
```

The normal lifecycle is `gcry_cipher_open()`, key and IV or counter configuration, optional additional-authenticated-data processing, encryption or decryption, optional tag retrieval or verification, and `gcry_cipher_close()`. `gcry_cipher_ctl()` provides reset, finalization, CBC, and other handle-specific controls.

## Message Digests and HMAC

Message digests use `gcry_md_hd_t`, whose public representation contains a private context pointer and an internal input buffer. Callers can open a digest, enable one or more algorithms, write data, read digest output, reset or copy the state, and close the handle.

The API includes SHA-1, SHA-2, SHA-3, SHAKE, BLAKE2, Whirlpool, GOST, Tiger, CRC, and legacy digest identifiers. HMAC is enabled with `GCRY_MD_FLAG_HMAC` and configured through `gcry_md_setkey()`.

`gcry_md_hash_buffer()` is the one-shot path for a single buffer. `gcry_md_hash_buffers()` accepts an array of `gcry_buffer_t` descriptors for scatter-gather input. `gcry_md_read()` finalizes the digest implicitly when required, while `gcry_md_final()` exposes an explicit control path.

```mermaid
flowchart TD
    Open["gcry_md_open"] --> Enable["Enable digest algorithm"]
    Enable --> Key["Optional HMAC key"]
    Key --> Write["Write one or more buffers"]
    Write --> Read["Read digest output"]
    Read --> Reset["Reset or close handle"]
```

## Message Authentication Codes

MAC operations use `gcry_mac_hd_t`. The interface supports HMAC, CMAC, GMAC, and Poly1305 families, with algorithm identifiers for SHA variants, AES, 3DES, Camellia, Twofish, Serpent, SEED, GOST, and related algorithms.

The lifecycle consists of opening a MAC handle, setting its key and optional IV, writing authenticated input, reading the resulting tag, verifying a supplied tag, and closing the handle. `gcry_mac_ctl()` and `gcry_mac_reset()` support control and reuse without allocating a new handle.

## Public-Key Cryptography

Public-key operations consume and produce S-expressions. The declared algorithms include RSA, DSA, ECC, Elgamal, ECDSA, ECDH, and EdDSA identifiers. Usage flags distinguish signing, encryption, certification, and authentication capabilities.

The primary operations are:

- `gcry_pk_encrypt()` and `gcry_pk_decrypt()` for public-key encryption workflows.
- `gcry_pk_sign()` and `gcry_pk_verify()` for signatures.
- `gcry_pk_genkey()` for key-pair generation from S-expression parameters.
- `gcry_pk_testkey()` for private-key sanity checks.
- `gcry_pk_get_keygrip()` for deriving a keygrip from public parameters.
- `gcry_pk_get_curve()` and `gcry_pk_get_param()` for elliptic-curve discovery and parameters.
- `gcry_pubkey_get_sexp()` for exporting a public or secret representation from a cryptographic context.

```mermaid
flowchart LR
    Parameters["Key parameters S-expression"] --> Generate["gcry_pk_genkey"]
    Generate --> KeyPair["Public and private S-expressions"]
    KeyPair --> Sign["Sign with private key"]
    KeyPair --> Encrypt["Encrypt with public key"]
    Sign --> Verify["Verify with public key"]
    Encrypt --> Decrypt["Decrypt with private key"]
```

## Key Derivation

`gcry_kdf_derive()` derives a caller-sized key from a passphrase, optional salt, an algorithm, a subalgorithm, and an iteration count. Declared KDF identifiers include simple S2K, salted S2K, iterated-and-salted S2K, PBKDF1, PBKDF2, and scrypt.

The caller supplies the output buffer and its size. The function returns a libgpg-error value, so invalid parameters and unsupported algorithms must be handled before the derived key is used.

## Randomness and Prime Generation

The random API provides standard, FIPS, and system RNG type identifiers and weak, strong, and very-strong random quality levels. It supports:

- Filling caller-owned buffers with `gcry_randomize()`.
- Allocating random bytes with normal or secure-memory functions.
- Adding external entropy with `gcry_random_add_bytes()`.
- Creating nonces with `gcry_create_nonce()`.
- Randomizing MPI values with `gcry_mpi_randomize()`.
- Triggering a fast random-pool poll through `gcry_fast_random_poll()`.

Prime-generation functions create primes, optional factor arrays, and group generators. A callback can accept or reject candidates at defined stages. `gcry_prime_check()` validates a candidate, and `gcry_prime_release_factors()` releases generated factor arrays.

Applications should select the random quality appropriate to the material being generated. The header specifically distinguishes session-key material from ordinary nonce generation and exposes secure-memory variants for sensitive random buffers.

## Memory, Callbacks, and Logging

Libgcrypt owns its allocation behavior and requires memory returned by Libgcrypt allocation functions to be released with `gcry_free()`. The interface provides normal, zero-initialized, secure, reallocating, duplicating, and non-failing allocation variants.

Applications may register handlers for:

- Progress notifications.
- Normal and secure allocation, reallocation, secure-memory checks, and freeing.
- Out-of-memory handling.
- Fatal errors.
- Logging.
- Text translation.

Logging helpers include formatted messages, hexadecimal buffers, MPIs, elliptic-curve points, and S-expressions. The logging-level enumeration ranges from continuation and informational messages through warnings, errors, fatal failures, bugs, and debug output.

```mermaid
flowchart TD
    Operation["Cryptographic operation"] --> Allocation["Libgcrypt allocation"]
    Operation --> Progress["Optional progress callback"]
    Operation --> Logging["Optional logging callback"]
    Operation --> Failure["Out-of-memory or fatal-error callback"]
    Allocation --> Secure["Normal or secure memory"]
    Secure --> Release["Release with gcry_free or type-specific release"]
```

## Ownership and Safety Rules

- Release cipher, digest, and MAC handles with their matching close function.
- Release contexts with `gcry_ctx_release()`.
- Release MPIs with `gcry_mpi_release()` and points with `gcry_mpi_point_release()`.
- Release S-expressions with `gcry_sexp_release()`.
- Release Libgcrypt-allocated strings and buffers with `gcry_free()`.
- Treat pointers returned directly into an S-expression as borrowed pointers.
- Use secure allocation flags or secure allocation functions for sensitive key material when the calling workflow requires it.
- Do not use opaque MPIs for arithmetic. The header restricts them to release and opaque-value access operations.
- Check every returned error before consuming an output object, tag, digest, key, or derived key.
- Avoid deprecated compatibility typedefs and internal declarations in new code.

## Build and Runtime Flow

The Aarch64 generated header is selected during the platform-specific build and compiled into consumers that need Libgcrypt declarations. At runtime, the linked Libgcrypt implementation performs the actual cryptographic work; osquery code interacts with it through the declared ABI.

```mermaid
sequenceDiagram
    participant Build as Aarch64 build
    participant Consumer as osquery consumer
    participant Header as gcrypt.h
    participant Library as Libgcrypt library
    Build->>Header: Select generated Aarch64 interface
    Build->>Consumer: Compile declarations and inline wrappers
    Consumer->>Library: Open and configure cryptographic handle
    Library-->>Consumer: Return status or output
    Consumer->>Library: Process data or key material
    Library-->>Consumer: Return digest, tag, ciphertext, or key result
    Consumer->>Library: Release owned resources
```

## Related Platform Variants

The module tree contains a corresponding Libgcrypt x86_64 interface with the same public type families and API role. The Aarch64 variant should be treated as an architecture-specific generated counterpart, not as a separate cryptographic design. Differences should be expected in generated build output and platform integration rather than in the conceptual handle lifecycle documented here.

The broader module tree also contains osquery core, table, event, filesystem, and utility modules. Those modules may consume cryptographic functionality indirectly through their linked dependencies, but the provided component set establishes this module as a header-level Libgcrypt interface and does not identify a specific osquery caller.

## Limitations of the Provided Component Set

The available source component is the generated public header. It exposes declarations, constants, type layouts intended for public use, and documented ownership contracts, but it does not include the Libgcrypt implementation sources, CMake target definition, link flags, runtime loading behavior, or direct osquery call sites. Consequently, algorithm availability at runtime depends on the linked library and its configuration, even when an identifier is present in the header.
