# Resource Limits

The Resource Limits sub-module implements `genUlimitInfo`, which reports limits for the process running osquery. It uses `getrlimit` and a compile-time map from stable names to platform resource constants.

## Supported Limit Names

The baseline map includes `cpu`, `fsize`, `data`, `stack`, `core`, `nofile`, `as`, `rss`, `memlock`, and `nproc`. Additional names are included only when the target platform defines the corresponding constant: `locks`, `sigpending`, `msgqueue`, `nice`, `rtprio`, `sbsize`, `npts`, `swap`, `kqueues`, and `umtxp`.

## Row Construction

For every mapped resource, `getLimit` calls `getrlimit`. Successful calls produce a row with:

- `type`: stable resource name
- `soft_limit`: current or soft limit
- `hard_limit`: maximum or hard limit

`RLIM_INFINITY` is represented by the string `unlimited`; finite values are converted to decimal strings. If a platform rejects a specific resource lookup, the failure is logged with `errno` text and enumeration continues.

## Processing Flow

```mermaid
flowchart TD
    Query["Ulimit Info Query"] --> Map["Resource Name Map"]
    Map --> GetLimit["getrlimit"]
    GetLimit --> Decision{{"Lookup Successful?"}}
    Decision -->|"yes"| Normalize["Normalize Finite or Unlimited Values"]
    Normalize --> Row["Append Limit Row"]
    Decision -->|"no"| Log["Log Error and Continue"]
    Row --> Result["QueryData Result"]
    Log --> Map
```

## Scope

These are limits for the osquery process, not a global host policy. They may reflect service-manager, shell, container, or launch configuration. The table intentionally reports the operating system's values without attempting to infer limits for other processes.
