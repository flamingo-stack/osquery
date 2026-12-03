# Osquery Tables Networking Curl

The Osquery Tables Networking Curl module provides TLS certificate inspection for network hosts. It resolves a hostname, establishes a TCP connection, performs a TLS handshake with OpenSSL, reads the peer certificate, and exposes certificate metadata as an osquery row. Although the module is grouped with networking and curl-related tables, the implementation shown here uses platform sockets and OpenSSL directly rather than invoking the curl command-line client.

The module is implemented in [`osquery/tables/networking/curl_certificate.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/curl_certificate.cpp). Its two indexed core components are the platform `addrinfo` type used during name resolution and the POSIX `timeval` type used for receive timeouts.

## Purpose And Scope

Osquery Tables Networking Curl is intended for host-level inspection of TLS certificates presented by remote endpoints. It supports:

- Hostname and optional port input.
- IPv4 and IPv6 address resolution through `getaddrinfo`.
- IPv4 preference when both address families are returned.
- TCP connection establishment with an optional receive timeout.
- TLS Server Name Indication through the requested hostname.
- Peer certificate extraction through OpenSSL.
- Certificate identity, issuer, validity, fingerprint, extension, signature, and PEM fields.
- Per-host failure isolation: a failed host is logged and does not prevent later hosts from being processed.

The code does not show certificate-chain traversal or explicit peer-certificate verification. The row is populated from the certificate returned by `SSL_get_peer_certificate` after the TLS connection attempt.

## Architecture Overview

The module sits between the osquery table engine and operating-system networking and cryptographic APIs. `genTLSCertificate` translates SQL constraints into requests, `getTLSCertificate` performs one network operation, and `fillRow` translates an OpenSSL `X509` object into an osquery row.

```mermaid
flowchart TD
    QueryEngine["Osquery Table Query Engine"] --> Generator["genTLSCertificate"]
    Generator --> Connector["getTLSCertificate"]
    Connector --> Resolver["getaddrinfo and addrinfo"]
    Resolver --> Socket["Platform TCP Socket"]
    Socket --> OpenSSL["OpenSSL TLS APIs"]
    OpenSSL --> Certificate["Peer X509 Certificate"]
    Certificate --> RowBuilder["fillRow"]
    RowBuilder --> Results["QueryData Results"]
    Results --> QueryEngine
```

## Component Responsibilities

### Query Generator

`genTLSCertificate(QueryContext& context)` is the table-facing entry point. It creates an empty `QueryData` result, reads all equality constraints on `hostname`, and processes each requested host independently.

It also reads two optional equality constraints:

- `dump_certificate`: enabled only when the constraint matches integer `1`.
- `timeout`: parsed as an integer, defaulting to `10` when parsing fails and ultimately falling back to the module default when the parsed value is invalid. Negative values are rejected and replaced with the default.

The source defines `DEFAULT_READ_TIMEOUT` as `4` seconds. Therefore, a missing timeout, an invalid timeout, or a negative timeout results in a four-second default. A positive timeout is passed to the connection routine.

### TLS Connection Routine

`getTLSCertificate` performs the network and TLS work for one hostname:

1. Initializes OpenSSL's library support.
2. Creates a generic TLS method and an `SSL_CTX`.
3. Parses an optional port from the hostname string.
4. Resolves the host and service with `getaddrinfo`.
5. Prefers the first IPv4 result while retaining the first result as a fallback.
6. Creates a stream socket and optionally sets `SO_RCVTIMEO`.
7. Connects the socket to the selected address.
8. Creates an OpenSSL `SSL` object and attaches a socket BIO.
9. Sets TLS Server Name Indication to the hostname without the port.
10. Performs a blocking TLS handshake with automatic retry mode.
11. Obtains the peer certificate.
12. Builds one row and appends it to the result set.

Resource cleanup is handled with scope guards and smart pointers. The socket, address list, OpenSSL context, SSL object, and certificate are released on both success and failure paths.

### Certificate Row Builder

`fillRow` extracts fields from an OpenSSL `X509` certificate. It handles subject and issuer names, serial number, validity dates, SHA-256 and SHA-1 fingerprints, certificate version, signature information, selected X.509 extensions, expiration state, request settings, and optional PEM output.

The helper functions divide certificate formatting into focused operations:

- `pem`: serializes an `X509` object into PEM text.
- `certversion`: converts OpenSSL's zero-based certificate version to the displayed version.
- `signature_algorithm`: returns the short OpenSSL name for the signature algorithm.
- `signature`: formats the certificate signature as colon-separated hexadecimal bytes.
- `certificate_extensions`: renders an extension and normalizes line endings into semicolon-separated text.
- `has_cert_expired`: compares the `notAfter` value with the current time.

## Request And Data Flow

```mermaid
sequenceDiagram
    participant Engine as Osquery Engine
    participant Generator as genTLSCertificate
    participant Resolver as getaddrinfo
    participant Socket as TCP Socket
    participant TLS as OpenSSL TLS
    participant Builder as fillRow

    Engine->>Generator: Provide hostname, dump_certificate, and timeout constraints
    Generator->>Resolver: Resolve host and selected port
    Resolver-->>Generator: Return address list
    Generator->>Socket: Create socket and apply receive timeout
    Socket-->>Generator: Establish TCP connection
    Generator->>TLS: Attach socket BIO and set server name
    TLS-->>Generator: Complete TLS handshake
    TLS-->>Builder: Return peer X509 certificate
    Builder-->>Generator: Return populated row
    Generator-->>Engine: Return QueryData
```

## Host And Port Handling

The input string is retained in the output `hostname` field. The connection routine separately derives `connect_hostname` and `port`:

- With no colon, the entire input is treated as the hostname and port `443` is used.
- With a colon followed by no port, the hostname portion is used and port `443` remains the default.
- With a non-empty port suffix, the suffix is passed to `getaddrinfo`.

The implementation searches for the first colon. Consequently, the shown parsing logic is designed for conventional hostname-and-port strings and does not provide dedicated bracketed IPv6 literal parsing.

## Address Resolution And Socket Selection

The resolver requests an unspecified address family, stream sockets, numeric service handling, and address-family configuration:

- `PF_UNSPEC` permits IPv4 or IPv6 results.
- `SOCK_STREAM` selects TCP-compatible endpoints.
- `AI_NUMERICSERV` treats the selected port as numeric.
- `AI_ADDRCONFIG` limits results according to locally configured address families.

The first resolver result is the fallback. The code then scans the list and selects the first `AF_INET` result when available. This means IPv4 is preferred, while IPv6 remains usable when no IPv4 result is returned.

## TLS Session Setup

The routine creates a generic TLS context with `TLS_method`, creates an SSL session, and attaches the connected socket through `BIO_new_socket`. It sets the TLS Server Name Indication extension using the port-stripped hostname. The session is configured with `SSL_MODE_AUTO_RETRY` and uses blocking I/O.

The code records a failure status when `SSL_connect` does not return success. It still attempts to retrieve the peer certificate afterward. If no certificate is available, the earlier handshake-related status is returned when applicable; otherwise, the routine reports that no certificate was found.

The implementation does not show a call that configures a trust store or verifies the peer certificate against a configured authority. Consumers should therefore interpret the result as certificate inspection data, not as an independent statement that the endpoint is trusted.

## Certificate Fields

The row begins with the requested `hostname` and may contain the following groups of values.

### Subject And Issuer Identity

The subject fields are extracted from the certificate subject name:

- `common_name`
- `organization`
- `organization_unit`

The corresponding issuer fields are:

- `issuer_common_name`
- `issuer_organization`
- `issuer_organization_unit`

Each name is read by its X.509 object identifier. If an expected name is absent, that field is not populated by the corresponding extraction step.

### Serial And Validity

The certificate serial number is converted to hexadecimal text and stored in `serial_number`. Validity dates are rendered through OpenSSL's `ASN1_TIME_print` and stored as `valid_from` and `valid_to`.

The `has_expired` field is the string `1` when the certificate's `notAfter` value is at or before the current time, and `0` otherwise.

### Fingerprints And Signature

The implementation computes both digest fingerprints:

- `sha256_fingerprint`: lowercase hexadecimal SHA-256 digest without separators.
- `sha1_fingerprint`: lowercase hexadecimal SHA-1 digest without separators.

Additional signature fields are:

- `version`: the displayed X.509 version.
- `signature_algorithm`: OpenSSL's short algorithm name.
- `signature`: colon-separated hexadecimal signature bytes.

### Extensions

The module renders selected certificate extensions into text fields:

- `subject_key_identifier`
- `authority_key_identifier`
- `key_usage`
- `extended_key_usage`
- `policies`
- `subject_alternative_names`
- `issuer_alternative_names`
- `info_access`
- `subject_info_access`
- `policy_mappings`
- `basic_constraint`
- `name_constraints`
- `policy_constraints`

When OpenSSL provides a printable extension representation, that representation is used. Otherwise, the raw extension data is printed. Trailing newline characters are removed, and embedded newline characters are replaced with semicolons.

### Request Metadata And Optional PEM

Every successfully built row includes:

- `timeout`: the effective timeout value passed to the connection routine.
- `dump_certificate`: `0` or `1`, reflecting whether PEM output was requested.

When `dump_certificate` is enabled, `pem` contains the complete certificate in PEM format. Since this field can be large and may contain sensitive infrastructure details, callers should request it only when certificate material is required.

## Processing And Failure Behavior

```mermaid
flowchart TD
    Start["Start Query"] --> Hosts["Read hostname constraints"]
    Hosts --> Options["Read dump_certificate and timeout"]
    Options --> Loop["Process Each Hostname"]
    Loop --> Resolve["Resolve Hostname"]
    Resolve --> ResolveOk{{"Resolution Succeeds?"}}
    ResolveOk -->|"No"| Log["Log Failure and Continue"]
    ResolveOk -->|"Yes"| Connect["Create Socket and Connect"]
    Connect --> ConnectOk{{"TCP Connection Succeeds?"}}
    ConnectOk -->|"No"| Log
    ConnectOk -->|"Yes"| Handshake["Perform TLS Handshake"]
    Handshake --> Cert["Read Peer Certificate"]
    Cert --> CertOk{{"Certificate Available?"}}
    CertOk -->|"No"| Log
    CertOk -->|"Yes"| Build["Build Certificate Row"]
    Build --> More{{"More Hosts?"}}
    Log --> More
    More -->|"Yes"| Loop
    More -->|"No"| Return["Return QueryData"]
```

Failures are returned as `Status` values from `getTLSCertificate`. The generator logs an informational message containing the requested host and failure reason, then continues with the next host. This behavior allows a query over multiple hosts to return successful rows even when one or more endpoints are unreachable, unresolvable, incompatible, or missing a peer certificate.

Notable failure points include:

- OpenSSL method or context creation.
- Windows Winsock initialization.
- Hostname resolution.
- Socket creation or receive-timeout configuration.
- TCP connection establishment.
- SSL object or BIO creation.
- Server Name Indication configuration.
- TLS handshake.
- Peer-certificate retrieval.

## Platform Considerations

The module has separate platform paths for socket setup and cleanup:

- Windows includes Winsock headers, calls `WSAStartup`, uses a millisecond `DWORD` receive timeout, closes sockets with `closesocket`, and calls `WSACleanup` through a scope guard.
- Non-Windows platforms use POSIX networking headers, a `timeval` receive timeout in seconds and microseconds, and close sockets with `close`.
- Both paths use the same OpenSSL certificate extraction and row-building logic.

The indexed `addrinfo` and `timeval` components represent the platform networking structures used by these paths. They are implementation dependencies rather than independently callable module services.

## Operational Guidance

Use a hostname constraint for each endpoint to inspect. The implementation iterates over equality values supplied for `hostname`; without such values, the shown generator has no hosts to process and returns an empty result set.

A positive `timeout` can bound socket receive operations. The timeout is applied through `SO_RCVTIMEO`; connection establishment and TLS behavior may also be influenced by platform socket semantics and OpenSSL's blocking behavior. Invalid or negative timeout input is not propagated as-is.

Use `dump_certificate = 1` only when the PEM representation is needed. For routine monitoring, the metadata fields and fingerprints provide substantially smaller results.

## Security And Privacy Considerations

Certificate metadata can disclose internal hostnames, organizational names, service naming conventions, and certificate policy information. PEM output contains the public certificate and can expose additional identity data. Protect query logs and downstream storage accordingly.

The module establishes outbound connections to every constrained hostname. Query authorization and scheduling should account for network reachability, DNS behavior, firewall policy, and the possibility that querying an endpoint may be observable by network controls.

The source shown does not demonstrate certificate trust validation. A certificate can be retrieved and described even when a consumer would not accept it as trusted. Applications requiring trust decisions should apply their own verification policy rather than relying solely on the presence of a returned row.

## Maintenance Notes

Changes to the certificate schema should be made consistently across row construction and any table declaration or generated schema associated with this source file. Changes to timeout interpretation should preserve the distinction between the four-second module default and an explicitly supplied positive value.

When modifying platform socket code, maintain the existing cleanup guarantees. In particular, address lists must be released with `freeaddrinfo`, sockets must be closed on every exit path, Windows Winsock must be cleaned up after initialization, and OpenSSL objects must be released through their existing guards or smart-pointer deleters.

The implementation source is the authoritative reference for behavior described here: [`curl_certificate.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/networking/curl_certificate.cpp).
