# Osquery Tables Networking Windows

The Osquery Tables Networking Windows module exposes Windows Firewall rules through the osquery table system. It is a Windows-specific networking table implementation backed by the Windows Firewall COM automation interfaces in `netfw.h`.

The module is intentionally narrow: its implementation discovers rules from `INetFwPolicy2`, converts each rule into the module's internal `WindowsFirewallRule` model, and renders the model as osquery `QueryData` rows.

## Purpose and Scope

The module supports endpoint inventory, firewall auditing, and security investigations by reporting the configured Windows Firewall rules. Each returned row can describe:

- Rule identity and associated application
- Allow or block action
- Enabled state and grouping
- Inbound or outbound direction
- TCP, UDP, Any, or other protocol values
- Local and remote addresses
- Local and remote ports when the rule is not an ICMP rule
- ICMP types and codes for ICMP rules
- Domain, private, and public profile applicability
- Associated service name

The supplied module tree contains one cohesive implementation unit, `windows_firewall_rules.cpp`, and its data model header, `windows_firewall_rules.h`. No additional child module is required because the implementation and model form a single table boundary rather than independent subsystems.

## Architecture Overview

```mermaid
flowchart LR
    Query["osquery table query"] --> Generator["genWindowsFirewallRules"]
    Generator --> Policy["INetFwPolicy2"]
    Policy --> Rules["INetFwRules"]
    Rules --> Enumerator["IEnumVARIANT"]
    Enumerator --> Model["WindowsFirewallRule"]
    Model --> Renderer["renderWindowsFirewallRules"]
    Renderer --> Rows["QueryData rows"]
```

The public table-generation function is `genWindowsFirewallRules`. It delegates Windows Firewall access to `getFirewallRules`, then delegates row conversion to `renderWindowsFirewallRules`. COM interfaces are wrapped in `InterfaceReleaser` so that acquired interfaces are released when their owning smart pointers leave scope.

## Component Responsibilities

### Windows Firewall Rule Model

`WindowsFirewallRule` is the normalized in-memory representation of one firewall rule. It stores the fields retrieved from `INetFwRule`, while preserving Windows-native enum and bitmask values until rendering:

| Field | Meaning |
| --- | --- |
| `name` | Display name of the firewall rule |
| `appName` | Application path or application association |
| `action` | Windows Firewall allow or block action |
| `enabled` | Whether the rule is enabled |
| `grouping` | Rule grouping metadata |
| `direction` | Inbound or outbound direction |
| `protocol` | Windows Firewall protocol identifier |
| `localAddresses` | Local address scope |
| `remoteAddresses` | Remote address scope |
| `localPorts` | Local port scope for non-ICMP rules |
| `remotePorts` | Remote port scope for non-ICMP rules |
| `icmpTypesCodes` | ICMP type and code scope for ICMP rules |
| `profileBitmask` | Domain, private, and public profile flags |
| `serviceName` | Associated Windows service name |

`WindowsFirewallRules` is a vector of these models. The header also declares `renderWindowsFirewallRules`, which keeps Windows API acquisition separate from osquery row construction.

### InterfaceReleaser

`InterfaceReleaser` is a templated COM smart-pointer deleter. Its call operator checks for a non-null interface pointer and invokes `Release()`. The implementation uses it for `INetFwPolicy2`, `INetFwRules`, `IUnknown`, `IEnumVARIANT`, and `INetFwRule` instances.

This ownership pattern is important because the Windows Firewall API returns reference-counted COM interfaces. It prevents leaks on normal returns and on error paths without introducing exception-based cleanup.

### Firewall Acquisition Pipeline

The acquisition pipeline performs the following operations:

1. Creates an `INetFwPolicy2` instance with `CoCreateInstance`.
2. Retrieves the policy's `INetFwRules` collection.
3. Obtains the collection's enumerator through `_NewEnum`.
4. Converts the enumerator to `IEnumVARIANT`.
5. Repeatedly calls `Next` to obtain one rule at a time.
6. Converts each `VARIANT` to `IDispatch` and queries `INetFwRule`.
7. Reads rule properties and appends the resulting model to `WindowsFirewallRules`.
8. Stops when enumeration returns `S_FALSE`.

```mermaid
sequenceDiagram
    participant Query as "osquery query"
    participant Generator as "Table generator"
    participant Policy as "INetFwPolicy2"
    participant Collection as "INetFwRules"
    participant Enum as "IEnumVARIANT"
    participant Rule as "INetFwRule"

    Query->>Generator: Request firewall rows
    Generator->>Policy: CoCreateInstance
    Policy->>Collection: get_Rules
    Collection->>Enum: get__NewEnum and QueryInterface
    loop For each firewall rule
        Enum->>Rule: Next and QueryInterface
        Rule-->>Generator: Rule properties
    end
    Generator-->>Query: QueryData rows
```

## Rule Property Extraction

`populateFirewallRule` reads each property in a fixed sequence. String-valued COM properties are accessed through `getString`, which invokes the requested `INetFwRule` getter, converts the returned `BSTR` with `bstrToString`, and releases the `BSTR` with `SysFreeString`.

The extraction sequence is:

1. Name
2. Application name
3. Action
4. Enabled state
5. Grouping
6. Direction
7. Protocol
8. Local addresses
9. Remote addresses
10. Local and remote ports, or ICMP types and codes
11. Profile bitmask
12. Service name

Each failed HRESULT is mapped to a `WindowsFirewallError` value and returned through the osquery `Expected` error path. The error message includes a human-readable description and the hexadecimal HRESULT.

## Protocol-Specific Fields

The module treats ICMP rules differently from port-based rules. For non-ICMP protocols, it reads local and remote ports and clears the ICMP output field. For ICMP versions, it reads ICMP types and codes and leaves the port fields empty.

```mermaid
flowchart TD
    Start["Read rule protocol"] --> Icmp{"ICMP protocol?"}
    Icmp -->|"No"| Ports["Read local and remote ports"]
    Icmp -->|"Yes"| Codes["Read ICMP types and codes"]
    Ports --> Profiles["Read profile bitmask"]
    Codes --> Profiles
    Profiles --> Service["Read service name"]
    Service --> Complete["Return WindowsFirewallRule"]
```

The source compares the protocol value with `NET_FW_IP_VERSION_V4` and `NET_FW_IP_VERSION_V6` to select the ICMP branch. Consumers should therefore treat empty port or ICMP columns as intentional, not as missing collection data.

## Row Rendering

`renderFirewallRule` converts one `WindowsFirewallRule` into an osquery `Row`:

- Actions become `Block` or `Allow`.
- Directions become `In` or `Out`.
- Known protocols become `TCP`, `UDP`, or `Any`.
- Boolean values are emitted through osquery's `INTEGER` representation.
- Profile bitmask flags become independent integer columns: `profile_domain`, `profile_private`, and `profile_public`.
- Unknown action, direction, or protocol values become empty strings rather than guessed labels.

`renderWindowsFirewallRules` applies this conversion to every model in the vector and returns `QueryData`.

## Error Handling and Logging

Errors are divided into acquisition errors and per-rule errors. Acquisition errors include failure to create the firewall policy, obtain the rule collection, create the enumerator, or obtain the enumerator interface. These errors abort the table generation and produce an empty `QueryData` result after logging.

Per-rule property failures are returned from `populateFirewallRule`. Failures converting a variant to `IDispatch` or obtaining the `INetFwRule` interface are logged while enumeration continues through the existing control flow. This allows a malformed or inaccessible individual rule to be diagnosed without changing the ownership model for the enumerator.

The implementation logs the final failure with `TLOG`, including the descriptive error and HRESULT. Unknown error enum values are represented with their numeric hexadecimal value.

## Ownership and Resource Safety

The implementation uses scoped ownership for all COM interfaces and temporary `VARIANT` values:

- `InterfaceReleaser<T>` calls `Release()` for COM interfaces.
- `VariantClearer` calls `VariantClear` for the enumerated `VARIANT`.
- `getString` always calls `SysFreeString` after a string getter returns.
- Local smart pointers release resources on success, failure, or early return.

This is especially significant because the acquisition path has multiple HRESULT checks. A failure at any stage must release previously acquired COM objects before returning.

## Operational Considerations

The table depends on the Windows Firewall COM API and therefore applies only to Windows builds. It reports the rules visible through the current Windows Firewall policy provider and does not independently infer effective connectivity. A rule row describes configured policy data; determining the final outcome for a particular packet may require considering rule precedence, profile state, address matching, and other Windows networking conditions.

Queries should account for potentially large rule collections. Selecting only the columns needed for an investigation can reduce result volume, while filtering by enabled state, action, direction, grouping, application name, or service name can make audits easier to interpret.

## Source Components

The module is implemented by the following verified source files:

- `osquery/tables/networking/windows/windows_firewall_rules.cpp` — COM policy access, enumeration, error handling, property extraction, and row rendering.
- `osquery/tables/networking/windows/windows_firewall_rules.h` — `WindowsFirewallRule`, `WindowsFirewallRules`, error enumeration, and renderer declaration.

## Summary

The Osquery Tables Networking Windows module is a focused adapter between the Windows Firewall COM API and osquery's table model. `WindowsFirewallRule` provides the stable internal shape, `InterfaceReleaser` provides deterministic COM cleanup, the acquisition helpers translate Windows policy objects into models, and the rendering helpers expose normalized rows to SQL consumers. Its error mapping, protocol-aware field selection, and profile bitmask expansion preserve useful Windows Firewall semantics while presenting them in an osquery-compatible format.
