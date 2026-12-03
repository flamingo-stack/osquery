# Osquery Utils Enum Class Hash

The Osquery Utils Enum Class Hash module provides a small, header-only hashing functor for C++ enumeration types. `EnumClassHash` converts an enum value to `std::size_t`, allowing strongly typed enum classes to be used as keys in unordered associative containers.

The implementation is intentionally narrow. It does not define an enum, own a container, or provide serialization. Its responsibility is to bridge enum-class values and the hash-function interface expected by standard unordered containers while preserving compile-time type safety.

## Purpose and Scope

The Osquery Utils Enum Class Hash module addresses a portability issue associated with standard-library support for enum-class hashing. The implementation documents itself as an interim compatibility helper for libc++ and libstdc++ behavior related to Library Working Group issue 2148.

The module contains one public type:

- `osquery::EnumClassHash` — a stateless function object whose call operator accepts an enum value and returns its underlying value represented as `std::size_t`.

The module is implemented in `osquery/utils/enum_class_hash.h` and is header-only. Including the header supplies the complete implementation; no separate compilation unit or runtime registration is required.

Source: [Enum Class Hash header](https://github.com/flamingo-stack/osquery/blob/main/osquery/utils/enum_class_hash.h)

## Position in the Osquery System

The module is a foundational utility rather than an executable service. Code that needs an unordered map or set keyed by an enum can include this header and provide `osquery::EnumClassHash` as the container's hash policy.

The supplied module tree identifies `EnumClassHash` as the sole core component. No child modules are defined beneath this module, and the available tree does not establish a specific runtime consumer. The utility is therefore best understood as a reusable dependency for C++ components that model finite states, categories, event kinds, or other enumerated values.

```mermaid
flowchart LR
    Caller["Osquery C++ component"] --> Include["enum_class_hash.h"]
    Include --> Functor["osquery::EnumClassHash"]
    Functor --> Container["std::unordered_map or std::unordered_set"]
    Container --> EnumKey["Strongly typed enum key"]
```

## Architecture Overview

`EnumClassHash` has no mutable state and no external dependencies beyond the C++ type-traits header. Its architecture consists of a public function object and a constrained call operator.

```mermaid
flowchart TD
    Header["enum_class_hash.h"] --> Namespace["osquery namespace"]
    Namespace --> HashType["EnumClassHash struct"]
    HashType --> Operator["Templated operator()"]
    Operator --> Trait["std::is_enum constraint"]
    Trait --> Conversion["static_cast to std::size_t"]
    Conversion --> HashResult["Hash value"]
```

### Component Responsibilities

| Component | Responsibility | State | Output |
|---|---|---|---|
| `enum_class_hash.h` | Exposes the complete utility definition | None | A reusable type |
| `osquery::EnumClassHash` | Supplies the hash-function object interface | Stateless | A callable object |
| `operator()` | Accepts an enum value after compile-time validation | None | `std::size_t` |
| `std::is_enum` | Restricts the template to enumeration types | Compile-time trait | Enablement or substitution failure |
| `static_cast<std::size_t>` | Converts the enum value into a hash representation | None | Integer hash value |

## API Reference

### `osquery::EnumClassHash`

```cpp
namespace osquery {

struct EnumClassHash {
  template <typename EnumClassType>
  typename std::enable_if<std::is_enum<EnumClassType>::value, std::size_t>::type
  operator()(EnumClassType t) const;
};

}  // namespace osquery
```

`EnumClassHash` is a function object. It can be default-constructed, copied, and passed as a template argument to standard unordered containers. Because it contains no data members, instances do not carry configuration or ownership responsibilities.

### `operator()`

The call operator has the following behavior:

1. It receives a value of template type `EnumClassType`.
2. `std::enable_if` participates in overload resolution only when `std::is_enum<EnumClassType>::value` is true.
3. The enum value is converted to `std::size_t` with `static_cast`.
4. The converted value is returned as the hash result.

The conversion is deterministic for a given enum type and value. It does not hash the textual name of an enumerator, inspect memory, allocate storage, or access global state.

## Hashing and Type Safety

C++ enum classes do not implicitly convert to integers in the same way that unscoped enumerations do. That intentional restriction prevents accidental mixing of enum values with unrelated integers, but it can also prevent a standard hash implementation from accepting an enum-class key on toolchains affected by the compatibility issue described in the header.

`EnumClassHash` preserves the enum-class boundary at its API while making the conversion explicit inside the hash functor. The `std::is_enum` constraint prevents the template from being selected for arbitrary classes, strings, pointers, or numeric types.

```mermaid
flowchart TD
    EnumValue["Enum class value"] --> Validate["Check std::is_enum"]
    Validate -->|"Valid enum type"| Convert["Explicit static_cast"]
    Convert --> SizeValue["std::size_t result"]
    Validate -->|"Other type"| Reject["Template not enabled"]
```

The returned value is based on the enum's underlying representation. As a result, the utility provides a direct hash policy rather than an independent mixing algorithm. The quality and distribution of the result depend on the enum values chosen by the type definition.

## Container Integration

The primary integration point is an unordered container whose key is an enum class. The hash functor is supplied as the third template parameter of `std::unordered_map` or as the second template parameter of `std::unordered_set`.

```cpp
#include <unordered_map>

#include "osquery/utils/enum_class_hash.h"

enum class QueryState {
  Pending,
  Running,
  Complete,
};

using QueryStateCounts =
    std::unordered_map<QueryState, std::size_t, osquery::EnumClassHash>;

QueryStateCounts counts;
counts[QueryState::Pending] = 1;
counts[QueryState::Running] = 2;
```

The lookup sequence is conceptually as follows:

```mermaid
sequenceDiagram
    participant Code as "Caller"
    participant Map as "Unordered container"
    participant Hash as "EnumClassHash"
    participant Bucket as "Hash bucket"
    Code->>Map: "Insert or look up enum key"
    Map->>Hash: "Invoke operator()"
    Hash-->>Map: "Return std::size_t"
    Map->>Bucket: "Select bucket from hash"
    Bucket-->>Map: "Locate key or entry"
    Map-->>Code: "Return result"
```

The functor does not compare keys and does not resolve collisions. Those responsibilities remain with the unordered container and its equality policy. Two distinct enum values that map to the same bucket are handled by the container's normal collision-resolution behavior.

## Processing Flow

The complete processing flow is small and synchronous:

```mermaid
flowchart TD
    Start["Caller supplies enum value"] --> Invoke["Call EnumClassHash::operator()"]
    Invoke --> Check["Evaluate std::is_enum"]
    Check -->|"False"| Disabled["Substitution failure"]
    Check -->|"True"| Cast["Cast enum to std::size_t"]
    Cast --> Return["Return hash value"]
    Return --> Use["Container uses hash value"]
```

There is no initialization phase, background work, locking, I/O, exception handling, or cleanup phase associated with this utility.

## Portability Considerations

The header includes `<type_traits>` because the implementation uses `std::enable_if` and `std::is_enum`. The return type also uses `std::size_t`, which is available through the standard headers used by the project and is appropriate for a hash result.

The compatibility rationale is explicit in the source comment: this is an ad hoc workaround for libc++ and libstdc++ behavior related to LWG issue 2148. The comment also states that the helper may eventually be removed. Consumers should therefore avoid treating `EnumClassHash` as a serialization format or as a permanent ABI contract.

Important portability properties are:

- The same enum value is converted using the same C++ cast semantics on a given target.
- The hash result is an in-process integer representation, not a stable cross-platform identifier.
- Changes to an enum's underlying type or enumerator values can change hash results.
- Persisted data must not depend on the numeric hash returned by this utility.
- The helper does not normalize values between architectures or standard-library implementations.

## Constraints and Non-Responsibilities

The Osquery Utils Enum Class Hash module deliberately does not:

- Generate human-readable names for enumerators.
- Validate whether an enum value is one of the declared enumerators.
- Provide a custom equality predicate.
- Improve distribution through bit mixing.
- Protect against invalid casts or malformed input values.
- Manage the lifetime of an unordered container.
- Provide thread synchronization.
- Guarantee stable hashes across builds, platforms, or enum-definition changes.

An enum value outside the set of named enumerators can still be passed to the functor if it is representable by the enum type. The functor treats it like any other enum value and performs the same cast.

## Maintenance Guidance

Changes to this header should be evaluated against all unordered-container call sites that use `EnumClassHash`, even though the module has only one core component. In particular, maintainers should preserve:

- The `osquery` namespace placement.
- The callable function-object interface.
- The enum-only constraint.
- The `std::size_t` return type expected by standard hash policies.
- Header-only usability.

If the minimum supported standard-library implementations gain consistent enum-class hashing support, the compatibility rationale should be revisited before removing the helper. Removal requires checking consumers and build configurations rather than changing only this header.

## Summary

The Osquery Utils Enum Class Hash module is a compact portability utility. `osquery::EnumClassHash` turns a strongly typed enum into a `std::size_t` hash value through an explicitly constrained call operator. Its stateless, header-only design makes it suitable for unordered containers while leaving storage, equality, collision handling, and lifecycle management to the C++ standard library.
