# Certificate Utilities

The Certificate Utilities sub-module provides OpenSSL-backed helpers for extracting normalized metadata from an `X509` certificate. It does not enumerate certificates itself; certificate table code can use these helpers to produce consistent identity, digest, key, usage, and validity fields.

## Extracted Attributes

The implementation supports:

- SHA-1 certificate digests as lowercase hexadecimal strings
- CA and self-signed status through `X509_check_ca` and `X509_check_issued`
- Key usage values translated from OpenSSL bit flags into comma-separated names
- Serial numbers converted from ASN.1 integers to hexadecimal
- Authority and subject key identifiers as hexadecimal byte strings
- Issuer and subject names in either deprecated one-line or modern one-line output
- Subject common name extraction from the CN attribute
- Signature and public-key algorithm names from OpenSSL NIDs
- RSA or DSA key size, or an EC curve name, as key strength
- Not-before and not-after values converted to epoch time

## Conversion Pipeline

```mermaid
flowchart LR
    Certificate["X509 Certificate"] --> Digest["Digest and Identifier Helpers"]
    Certificate --> Names["Issuer Subject and CN Helpers"]
    Certificate --> Keys["Key Algorithm and Strength Helpers"]
    Certificate --> Usage["CA and Key Usage Helpers"]
    Certificate --> Validity["ASN.1 Validity Helpers"]
    Validity --> Print["ASN1_TIME_print"]
    Print --> Parse["POSIX strptime and mktime"]
    Digest --> Output["Optional Normalized Strings"]
    Names --> Output
    Keys --> Output
    Usage --> Output
    Parse --> Epoch["Epoch Timestamps"]
```

## Memory And Failure Handling

Memory-backed BIO objects are owned by a `UniqueBIO` alias and released with `BIO_free`. OpenSSL allocations for names, big numbers, and public keys are released with their matching OpenSSL deallocators. Helpers return `boost::none` when an OpenSSL object is missing, conversion fails, or an algorithm is unsupported.

The key-strength helper reports RSA and DSA strength as the OpenSSL key size multiplied by eight. For EC keys it reports the named curve rather than a bit count. Other key types return no value. Key usage flags are translated using the static mapping defined from OpenSSL's X.509 v3 definitions.

## Time Semantics

ASN.1 times are first rendered in GMT using `ASN1_TIME_print`, then parsed with the expected month, day, time, year, and zone format. The conversion sets `tm_isdst` to `-1` before calling `mktime`, allowing the C library to determine daylight-saving behavior. Consumers should treat a missing optional timestamp as conversion failure rather than as epoch zero.

## Compatibility Note

The `use_deprecated_output` argument allows callers to retain the legacy `X509_NAME_oneline` representation or use `X509_NAME_print_ex` with `XN_FLAG_ONELINE`. This preserves compatibility while allowing newer consumers to select the preferred formatting.
