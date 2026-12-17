
# Security

This guide covers the security-relevant surfaces of the `osquery` repository (`flamingo-stack/osquery`): the OpenFrame authentication/token components, the database and storage abstractions, input handling in the SQL and table layers, and the conventions enforced by the repository's active code-review rules. osquery runs with elevated/root privileges on most hosts to collect system telemetry, so the patterns below exist to keep that privileged surface narrow and auditable.

> The repository ecosystem graph currently records no upstream dependencies and no downstream consumers for `osquery`, and coverage is **partial** — one repository is not indexed. An empty consumer list is not proof that nothing depends on these components; treat OpenFrame authentication/encryption symbols as a public contract even though no consumer currently shows up in the graph.

## Authentication And Authorization Patterns

osquery itself is a host-agent / SQL query engine rather than a web service, so "authentication" here means two distinct things: (1) how the OpenFrame integration authenticates the running agent to OpenFrame's backend services, and (2) how the process drops operating-system privileges once it no longer needs them.

### OpenFrame Token Lifecycle

The `openframe/` directory implements a small, focused authentication subsystem used to attach OpenFrame identity to the running osquery instance:

- `openframe/openframe_authorization_manager.h` / `.cpp` — `OpenframeAuthorizationManager` is a `boost::noncopyable` singleton that holds the current bearer token in memory (`token_`) and exposes `updateToken(const std::string&)` and `getToken() const`. The constructor/destructor are private; only `OpenframeAuthorizationManagerProvider` may construct it.
- `openframe/openframe_authorization_manager_provider.h` — `OpenframeAuthorizationManagerProvider::getInstance()` returns the single process-wide instance using a function-local `static`, which is thread-safe under C++11 initialization semantics.
- `openframe/openframe_token_extractor.h` / `.cpp` — `OpenframeTokenExtractor::extractToken()` reads the token file at `token_file_path_`. A file that is exactly a JWT (three base64url parts, trailing whitespace ignored) is the token itself; anything else is the format older agents write, whose first line is ciphertext handed to the injected `OpenframeEncryptionService` for decryption.
- `openframe/openframe_token_refresher.h` / `.cpp` — `OpenframeTokenRefresher` runs a background thread that calls `extractor_->extractToken()` every 5 seconds and, if the token differs from the one currently held by `OpenframeAuthorizationManagerProvider`, calls `updateToken()` to rotate it in place. It is started even when the first read at start-up fails, so a token written later is picked up within 5 seconds.

```mermaid
flowchart LR
    TokenFile["Token File (plain JWT, or ciphertext from older agents)"] --> Extractor["OpenframeTokenExtractor"]
    Extractor --> Encryption["OpenframeEncryptionService"]
    Encryption --> Extractor
    Refresher["OpenframeTokenRefresher (background thread, 5s interval)"] --> Extractor
    Refresher --> Manager["OpenframeAuthorizationManagerProvider"]
    Manager --> Token["OpenframeAuthorizationManager token_"]
    Consumer["OpenFrame-aware Caller"] --> Manager
```

Key properties of this design worth preserving when you touch this code:

- The token file holds the plain JWT, or AES-256-GCM ciphertext written by older agents. The key every agent passes is a published constant, so encryption never protected the token from a local reader: the protection is the permissions of the agent's secured directory. A failed decrypt never falls back to reading the file as plain.
- Rotation is polling-based (every 5 seconds) rather than push-based, so a revoked token can remain valid in memory for up to that interval.
- All extraction/refresh failures are caught and logged (`LOG(ERROR)`) rather than propagated, so a refresh failure never crashes the agent; the previous valid token is kept until a new one successfully decrypts.
- `OpenframeTokenRefresher`'s and `OpenframeTokenExtractor`'s constructors **throw `std::runtime_error`** on invalid construction arguments (null extractor or encryption service, empty token path). `OpenframeEncryptionService` does not throw on an empty secret: it uses the published legacy key, and `decrypt()` refuses a secret that is not 32 bytes. This currently diverges from the repository convention described below.

### Privilege Dropping

Outside of OpenFrame, the core privilege-authorization mechanism in osquery is `DropPrivileges`, exercised extensively in `osquery/core/tests/posix/permissions_tests.cpp`. The tests demonstrate the expected usage pattern:

- `DropPrivileges::get()` returns a scoped dropper; while the returned object is alive, the effective uid/gid is lowered.
- `dropTo(uid, gid)` and `dropToParent(path)` (path-ownership-based dropping) are the two supported drop strategies.
- Attempting to drop back "up" to root is intentionally rejected (`EXPECT_FALSE(dropper->dropTo(0, 0))`), preventing privilege escalation through re-entrant drop calls.
- When the scoped dropper goes out of scope, effective uid/gid are restored to the original (usually root) identity automatically.
- Dropping is validated to be safe across concurrent threads (`test_multi_thread_permissions`, `test_multi_thread_poll`), since privilege state is process-wide, not per-thread.

When writing code that touches the filesystem or performs operations that do not require root, scope a `DropPrivileges::get()` dropper as tightly as possible around that operation rather than dropping for the lifetime of a whole component.

## Data Encryption And Secure Storage

### AES-256-GCM Token Decryption

`openframe/openframe_encryption_service.h` / `.cpp` implements `OpenframeEncryptionService`, the only encryption primitive in this repository's own code (as opposed to vendored third-party crypto libraries under `libraries/cmake/source/libgcrypt*`). It uses OpenSSL's EVP interface with AES-256-GCM:

- It only reads token files written by older agents. Its key is `--openframe-secret`; an empty one means the published legacy key, and `decrypt()` refuses a key that is not 32 bytes.
- `KEY_SIZE = 32` bytes (256-bit key), `IV_SIZE = 12` bytes (96-bit GCM nonce), `TAG_SIZE = 16` bytes (128-bit authentication tag).
- `decrypt(const std::string& data)` expects `data` to be base64-encoded `IV || ciphertext || TAG`, in that order.
- It base64-decodes via `base64Decode`, validates the decoded size is at least `IV_SIZE + TAG_SIZE`, then slices out the IV (first 12 bytes), tag (last 16 bytes), and ciphertext (the remainder).
- Decryption uses `EVP_DecryptInit_ex` with `EVP_aes_256_gcm()`, sets the authentication tag with `EVP_CIPHER_CTX_ctrl(..., EVP_CTRL_GCM_SET_TAG, ...)` **before** finalizing, and calls `EVP_DecryptFinal_ex` — which will fail if the tag does not verify, giving tamper detection for free.
- All OpenSSL failures funnel through `handleOpenSSLError()`, which drains the OpenSSL error queue with `ERR_get_error()`/`ERR_error_string_n` and raises a single aggregated `std::runtime_error`.

```mermaid
sequenceDiagram
    participant File as Token File (older format)
    participant Extractor as OpenframeTokenExtractor
    participant Enc as OpenframeEncryptionService
    participant OpenSSL

    Extractor->>File: read one line (base64 ciphertext)
    Extractor->>Enc: decrypt(data)
    Enc->>Enc: base64Decode(data)
    Enc->>Enc: split IV, ciphertext, TAG
    Enc->>OpenSSL: EVP_DecryptInit_ex(AES-256-GCM, secret, iv)
    Enc->>OpenSSL: EVP_CIPHER_CTX_ctrl(SET_TAG, tag)
    Enc->>OpenSSL: EVP_DecryptUpdate / EVP_DecryptFinal_ex
    OpenSSL-->>Enc: plaintext or tag-verification failure
    Enc-->>Extractor: decrypted token string
```

Guidance for anyone extending this service:

- Never log the `secret_` key, the raw decrypted token, or the base64 ciphertext at `INFO` or `WARNING` level; only log high-level outcomes (`"Openframe token refreshed"`, `"Failed to decrypt token: ..."` without the payload).
- The `secret_` is held as a `std::string` member for the lifetime of the service; keep its scope as narrow as practical and avoid copying it into additional containers.
- The authentication tag check inside `EVP_DecryptFinal_ex` is what rejects tampered or corrupted ciphertext — never bypass this by skipping `EVP_CIPHER_CTX_ctrl(EVP_CTRL_GCM_SET_TAG, ...)`, and never switch to a non-AEAD cipher mode for token material without an explicit integrity check of your own.

### Database And On-Disk Storage

The storage layer — documented in [Database Core](../../reference/architecture/osquery-database/database_core_overview.md) and [Ephemeral Storage](../../reference/architecture/osquery-database/ephemeral_storage_overview.md) — is the other place secrets or sensitive host data could persist to disk:

- Production deployments back the `database` registry with the `rocksdb` plugin at a path controlled by the `database_path` flag (aliased by `db_path`).
- `disable_database` switches the active plugin to `ephemeral`, an in-memory, process-local map implemented in `osquery/database/ephemeral.cpp` that is discarded on process exit (`setUp` always starts from an empty map). Use `ephemeral` for tests and non-durable runs only — it provides no crash recovery or persistence guarantees, so it must never be the only "storage" of sensitive material in production.
- `database_dump` prints the contents of known domains (`configurations`, `queries`, `events`, `logs`, `carves`, `distributed`, `distributed_running`, `query_performance`) — treat this flag as a diagnostic/debug-only switch, since it will surface whatever is stored in those domains, including configuration content.
- All operations acquire a reader/writer lock around the database reset mutex; a failed persistent-store setup falls back to `ephemeral` rather than leaving the registry without an active plugin, which avoids the failure mode of writes silently going nowhere.

When adding a new domain or a new kind of data to the database, assume it may later be exposed via `database_dump` or a `scan` request, and do not store plaintext secrets in any `database` domain — encrypt first using a service equivalent to `OpenframeEncryptionService`.

## Input Validation And Sanitization

osquery accepts two broad classes of untrusted input: SQL text (interactive shell, scheduled queries, distributed queries, extensions) and host data read from the operating system (files, process tables, event streams). Both are documented extensively in the reference architecture.

- The [Database Core](../../reference/architecture/osquery-database/database_core_overview.md) request protocol (`get`, `put`, `putBatch`, `remove`, `remove_range`, `scan`, `reset`) explicitly validates action names, required fields, JSON well-formedness for batch input, and range ordering, returning failure `Status` objects for anything malformed rather than attempting a best-effort operation. Follow this same "validate explicitly, fail with `Status`" pattern for any new registry action.
- [Ephemeral Storage](../../reference/architecture/osquery-database/ephemeral_storage_overview.md) validates that `removeRange`'s lower bound is not greater than the upper bound before acting, and treats a `scan` maximum of zero as "unbounded" rather than "zero results" — a subtlety to preserve if you reimplement scan semantics elsewhere, since silently reinterpreting "0" as "no results" would be a behavior change, not just a cosmetic one.
- Table plugins such as the example in `external/examples/read_only_table/main.cpp` build `TableRows` from a `QueryContext& request`; any constraints extracted from that context (paths, file names, registry keys, PIDs) should be treated as attacker-influenced on any host where an unprivileged user can submit queries through an extension or the shell, and validated before being used to open files, spawn processes, or form shell commands.
- `OpenframeTokenExtractor::extractToken()` parses the raw file only to tell the two formats apart: a character-class scan for exactly three non-empty base64url parts, with no decoding. Keep that check this narrow, and send everything else to `OpenframeEncryptionService::decrypt` unchanged.

### Example: Defensive Size Checks Before Cryptographic Operations

`OpenframeEncryptionService::decrypt` validates decoded input length before slicing it:

```cpp
auto decoded = base64Decode(data);
if (decoded.size() < IV_SIZE + TAG_SIZE) {
    throw std::runtime_error("Invalid encrypted data size");
}
```

Any new code that parses a fixed-layout binary blob (IV + ciphertext + tag, or similar framed formats) should perform an equivalent minimum-length check before indexing into the buffer, to avoid out-of-bounds reads on truncated or malicious input.

## Common Security Vulnerabilities And Mitigations

| Vulnerability Class | Where It Applies In This Repository | Mitigation In Place / Expected |
|---|---|---|
| Privilege escalation via file ownership | Filesystem operations run as root (osqueryd) | `DropPrivileges` (`osquery/core/tests/posix/permissions_tests.cpp`) scopes elevated access and refuses to re-escalate back to root (`dropTo(0, 0)` fails) |
| Plaintext secret storage | OpenFrame token persisted to disk | The token file holds the plain JWT (or, from older agents, ciphertext under a published key) and relies on the secured directory's permissions; osquery never writes the token back to disk |
| Tampered ciphertext / token forgery | Token file content | GCM authentication tag verification inside `EVP_DecryptFinal_ex` rejects any ciphertext whose tag does not match |
| Truncated/malformed binary input causing out-of-bounds reads | `OpenframeEncryptionService::decrypt`, any binary parsing in table plugins | Explicit `decoded.size() < IV_SIZE + TAG_SIZE` check before slicing |
| Swallowed exceptions crashing a background thread | `OpenframeTokenRefresher::process()` | Catches `std::exception` and `...` around the whole refresh cycle, logs via `LOG(ERROR)`, and continues the loop rather than terminating the thread |
| Uninitialized/invalid cryptographic objects | `OpenframeEncryptionService::decrypt`, `OpenframeTokenExtractor` and `OpenframeTokenRefresher` constructors | `decrypt()` refuses a secret that is not 32 bytes (an empty secret means the published legacy key); the constructors reject a null dependency or an empty token path by throwing immediately rather than operating half-configured |
| Database left with no active backend after a storage failure | `osquery/database/database.cpp` | Reset path activates the `ephemeral` plugin and reports failure rather than leaving the registry without a working plugin |
| Convention drift that reintroduces exceptions instead of `Status` in osquery-namespace code | `openframe/*.cpp` currently throws `std::runtime_error` from several constructors and `decrypt()` | Flagged by active repository rule `OSQUERY-003`/`OSQUERY-010` — see Security Testing and Code Review Guidelines below |

> **Known deviation:** the current `openframe/` implementation throws `std::runtime_error` from constructors and from `OpenframeEncryptionService::decrypt`, and defines its classes outside `namespace osquery` in several files, and some omit the standard copyright/SPDX header. These are flagged by the active review rules `OSQUERY-001`, `OSQUERY-002`, `OSQUERY-003`, and `OSQUERY-010` (see below) as non-conformant with the rest of the codebase. Do not copy this pattern into new code; follow the rules instead.

## Security Testing And Code Review Guidelines

### Active Repository Rules

The following rules are enforced by automated review on this repository and apply directly to any security-sensitive change under `openframe/`, `osquery/`, `plugins/`, or `external/`:

- **OSQUERY-001** — every new `.cpp`/`.h` file must carry the canonical copyright/SPDX header block (`Copyright (c) 2014-present, The osquery authors`, `SPDX-License-Identifier: (Apache-2.0 OR GPL-2.0-only)`). Files such as `openframe_token_extractor.cpp` and `openframe_token_refresher.cpp` currently omit it and are called out as needing correction.
- **OSQUERY-002** — all production C++ under `osquery/`, `plugins/`, `external/`, and `openframe/` must wrap its definitions in `namespace osquery { ... }`. `OpenframeEncryptionService` and `OpenframeTokenExtractor` currently define their classes at global scope, which is flagged as inconsistent.
- **OSQUERY-003** — fallible operations must return `osquery::Status` (`Status::success()`, `Status::failure("message")`, or `Status(code, message)`), and callers must check `.ok()`. Throwing `std::runtime_error` inside `osquery`-namespace code — as the current `OpenframeEncryptionService` constructor and `decrypt()` do — is non-conformant.
- **OSQUERY-004 / OSQUERY-004-2** — all diagnostic output must go through `LOG(INFO)`/`LOG(WARNING)`/`LOG(ERROR)`/`VLOG(1)` from `<osquery/logger/logger.h>`. Direct `std::cerr`/`std::cout`/`printf` is reserved for Python test utilities and CLI tooling, not C++ production or plugin code.
- **OSQUERY-009-2** — OpenFrame-specific behavior must be gated at runtime on the `FLAGS_openframe_mode` flag rather than compile-time `#ifdef` guards, so the same binary can run in standard or OpenFrame mode.
- **OSQUERY-010** — files under `openframe/` must follow the same structural conventions as `osquery/`: copyright header, `osquery` namespace, and `Status`-based error handling. This is a consolidated rule explicitly calling out the current gaps in `openframe_encryption_service.cpp` and `openframe_authorization_manager.cpp`.

Before submitting a change to any security-relevant file, run it mentally (or with your reviewer tooling) against this checklist: header present, inside `namespace osquery`, fallible paths return `Status` instead of throwing, logging goes through `LOG`/`VLOG`, and any OpenFrame-only branch is gated on `FLAGS_openframe_mode` rather than a preprocessor macro.

### Test Coverage Expectations

- Privilege-dropping changes should be exercised the way `osquery/core/tests/posix/permissions_tests.cpp` does: explicit drop/restore (`test_explicit_drop`), ownership-based drop (`test_path_drop`), a drop that actually restricts file access (`test_functional_drop`), drop-to-a-named-user (`test_nobody_drop`), and concurrent-thread behavior (`test_multi_thread_permissions`, `test_multi_thread_poll`). Tests that require root skip gracefully with `LOG(WARNING)` rather than failing in restricted CI environments.
- Cryptographic and token-handling code should be tested for the failure paths, not just the happy path: empty secret, null extractor, too-short ciphertext, and tag-verification failure (tampered ciphertext) should all produce a clear, non-crashing error.
- Database-layer changes should validate both the success path and the explicit failure `Status` returns described in [Database Core](../../reference/architecture/osquery-database/database_core_overview.md) — invalid actions, missing required fields, malformed JSON, and invalid ranges.

For broader test-writing conventions and how to run the suite, see [Testing](../testing/README.md). For the general review and PR process, see [Contributing Guidelines](../contributing/guidelines.md).

## Environment Variables And Secrets Management

osquery's runtime configuration is primarily flag-driven (gflags, see [gflags](../../reference/architecture/gflags/gflags.md)) rather than environment-variable driven, and the repository material shown here defines no secret credentials in source: the one embedded key, the legacy token key in `openframe/openframe_encryption_service.cpp`, is a published constant every agent passes today, kept only to read token files from older agents. Key points for secrets handling:

- The OpenFrame bearer token lives on disk as the plain JWT, or as ciphertext written by older agents (read by `OpenframeTokenExtractor`), and in process memory (held by `OpenframeAuthorizationManager` via `OpenframeAuthorizationManagerProvider::getInstance()`). There is no code path in this repository that writes the token back to disk or logs it.
- The AES-256-GCM `secret_` passed into `OpenframeEncryptionService`'s constructor is the `--openframe-secret` flag. An empty one means the published legacy key, and `decrypt()` refuses a key that is not 32 bytes.
- Database-related flags (`database_path` / `db_path`, `disable_database`, `database_dump`) control where and whether state is persisted to disk; treat `database_dump` as a local-debugging-only flag because it will print the contents of the `configurations`, `queries`, and other domains, which may include sensitive configuration.
- Refer to your environment configuration for the actual token file path and secret provisioning mechanism used in your deployment; neither is hardcoded in this repository's source.

For general environment setup (build flags, required toolchains, dependency configuration), see [Environment Setup](../setup/environment.md) and [Local Development](../setup/local-development.md). For the broader system architecture these components fit into, see [Architecture](../architecture/README.md) and the generated [Ecosystem](../../reference/architecture/ecosystem.md) reference.
