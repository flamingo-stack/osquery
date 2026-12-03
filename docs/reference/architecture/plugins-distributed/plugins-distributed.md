# Plugins Distributed

The Plugins Distributed module provides the TLS-backed distributed query plugin for osquery. It retrieves distributed queries from a configured HTTPS endpoint and submits query results to a second endpoint. The module adapts the distributed-query plugin interface to osquery's TLS transport and JSON serialization utilities.

The implementation is centered on `TLSDistributedPlugin`, registered as the `distributed` plugin under the `tls` name. Its behavior is configured through endpoint and retry flags, while the distributed-query request and result payloads are represented as JSON.

## Responsibilities

The Plugins Distributed module is responsible for:

- Registering the TLS distributed plugin with the osquery plugin registry.
- Converting configured distributed-query endpoints into request URIs.
- Requesting pending distributed queries over TLS or HTTPS.
- Adding the `_verb` value required by the query-retrieval request.
- Parsing result JSON before transmission.
- Sending distributed-query results over TLS or HTTPS.
- Applying the configured maximum request-attempt count to both operations.

It does not execute SQL queries itself, schedule distributed work, or interpret the returned query payload. Those responsibilities belong to the distributed-query and query-execution layers that invoke the plugin interface.

## Architecture Overview

The module is a narrow adapter between the distributed plugin abstraction and the remote TLS request helper.

```mermaid
flowchart LR
    DistributedEngine["Distributed Query Engine"] -->|"getQueries or writeResults"| Plugin["TLSDistributedPlugin"]
    Plugin -->|"build URI and send JSON"| TLSHelper["TLSRequestHelper"]
    TLSHelper -->|"TLS or HTTPS request"| ReadEndpoint["Distributed Query Read Endpoint"]
    TLSHelper -->|"TLS or HTTPS request"| WriteEndpoint["Distributed Query Write Endpoint"]
    Plugin -->|"registered as distributed tls"| Registry["osquery Plugin Registry"]
    Plugin -->|"JSON payload"| Serializer["JSONSerializer"]
```

### Component Responsibilities

| Component | Responsibility in the Plugins Distributed module |
| --- | --- |
| `TLSDistributedPlugin` | Implements distributed query retrieval and result submission. |
| `DistributedPlugin` | Supplies the plugin interface overridden by `TLSDistributedPlugin`. |
| `TLSRequestHelper` | Builds transport-ready URIs and performs retryable TLS requests. |
| `JSONSerializer` | Serializes JSON request parameters for the remote transport. |
| `JSON` | Builds retrieval parameters and parses result payloads. |
| osquery plugin registry | Makes the implementation available as the `distributed` / `tls` plugin. |

The implementation is defined in [`plugins/distributed/tls_distributed.cpp`](https://github.com/flamingo-stack/osquery/blob/main/plugins/distributed/tls_distributed.cpp).

## Plugin Registration

The registration statement associates the implementation with the distributed plugin category and the `tls` implementation name:

```cpp
REGISTER(TLSDistributedPlugin, "distributed", "tls");
```

At runtime, osquery can select this implementation through the distributed plugin mechanism. Registration is separate from endpoint configuration: registration identifies the implementation, while flags determine where it sends and retrieves data.

## Configuration Flags

The module declares three flags:

| Flag | Type | Default | Purpose |
| --- | --- | --- | --- |
| `distributed_tls_read_endpoint` | string | Empty string | TLS or HTTPS endpoint used to retrieve pending distributed queries. |
| `distributed_tls_write_endpoint` | string | Empty string | TLS or HTTPS endpoint used to submit distributed-query results. |
| `distributed_tls_max_attempts` | unsigned 64-bit integer | `3` | Maximum number of attempts passed to each TLS request. |

The endpoint flags are converted into internal URI values during setup. The module does not provide endpoint defaults, credentials, payload schemas, or retry backoff policy in this file; those details are handled by the surrounding TLS transport and deployment configuration.

## Lifecycle

### Setup

`setUp()` transforms both configured endpoint strings through `TLSRequestHelper::makeURI` and stores the resulting values in the plugin instance:

```cpp
Status TLSDistributedPlugin::setUp() {
  read_uri_ = TLSRequestHelper::makeURI(FLAGS_distributed_tls_read_endpoint);
  write_uri_ = TLSRequestHelper::makeURI(FLAGS_distributed_tls_write_endpoint);
  return Status(0, "OK");
}
```

Setup always returns an OK status after URI construction. Transport failures are therefore expected during the later read or write operation rather than during this initialization method.

```mermaid
flowchart TD
    Start["Plugin setup"] --> ReadFlag["Read distributed TLS read endpoint"]
    ReadFlag --> MakeRead["Build read URI"]
    MakeRead --> WriteFlag["Read distributed TLS write endpoint"]
    WriteFlag --> MakeWrite["Build write URI"]
    MakeWrite --> Ready["Plugin ready"]
```

## Query Retrieval Flow

`getQueries()` creates a JSON parameter object, sets `_verb` to `POST`, and delegates the request to `TLSRequestHelper::go` using the read URI. The helper receives the maximum-attempt flag and writes the response into the caller-provided `json` string.

```mermaid
sequenceDiagram
    participant Engine as Distributed Query Engine
    participant Plugin as TLSDistributedPlugin
    participant Helper as TLSRequestHelper
    participant Server as Read Endpoint
    Engine->>Plugin: getQueries(json)
    Plugin->>Plugin: Create JSON parameters
    Plugin->>Plugin: Add _verb = POST
    Plugin->>Helper: go(read URI, parameters, json, max attempts)
    Helper->>Server: Send TLS or HTTPS request
    Server-->>Helper: Distributed query JSON
    Helper-->>Plugin: Populate json and return status
    Plugin-->>Engine: Return status and query payload
```

The retrieval method does not parse the returned query document in this module. It passes the response through to the distributed-query consumer together with the transport status.

## Result Submission Flow

`writeResults()` first parses the supplied string into a `JSON` object. This validates that the result payload is acceptable to the JSON representation used by the remote serializer. If parsing fails, the method returns the parsing status and makes no network request.

When parsing succeeds, the method sends the JSON object to the configured write URI. The response body is stored in a local string and intentionally ignored because result submission is status-oriented in this implementation.

```mermaid
flowchart TD
    Receive["Receive result JSON string"] --> Parse["Parse into JSON object"]
    Parse --> Valid{{"JSON valid?"}}
    Valid -->|"No"| ParseError["Return parse error"]
    Valid -->|"Yes"| Send["Send JSON to write URI"]
    Send --> Response["Ignore response body"]
    Response --> ReturnStatus["Return transport status"]
```

The corresponding operation can be summarized as follows:

```cpp
Status TLSDistributedPlugin::writeResults(const std::string& json) {
  JSON params;
  Status s = params.fromString(json);

  if (!s.ok()) {
    return s;
  }

  std::string response;
  return TLSRequestHelper::go<JSONSerializer>(
      write_uri_, params, response, FLAGS_distributed_tls_max_attempts);
}
```

## Request And Error Semantics

### Retrieval Requests

- The retrieval request uses the URI prepared from `distributed_tls_read_endpoint`.
- The request parameters include `_verb` with the value `POST`.
- The response is returned through the `json` output argument.
- The TLS helper determines the final transport status after applying the configured attempt limit.

### Result Requests

- The result string must parse successfully as JSON before transmission.
- A parse failure is returned immediately.
- A valid result is serialized through `JSONSerializer` and sent to the URI prepared from `distributed_tls_write_endpoint`.
- The remote response body is not exposed to the caller.
- The helper's status is returned to the distributed-query caller.

### Retry Boundary

Both `getQueries()` and `writeResults()` pass `distributed_tls_max_attempts` to the same request helper. The plugin therefore centralizes the retry limit but delegates retry behavior, transport errors, and TLS details to `TLSRequestHelper`.

## Dependencies And Integration Points

The source file includes the following osquery subsystems:

| Integration point | How Plugins Distributed uses it |
| --- | --- |
| `osquery/distributed/distributed.h` | Provides the `DistributedPlugin` base interface. |
| `osquery/remote/transports/tls.h` | Provides the TLS request helper used for URI construction and network calls. |
| `osquery/remote/serializers/json.h` | Selects JSON serialization for requests. |
| `osquery/remote/utility.h` | Supplies remote-request support used by the TLS transport path. |
| `osquery/utils/json/json.h` | Represents request parameters and validates result JSON. |
| `osquery/core/flags.h` | Supports the endpoint and retry flags. |
| `osquery/registry/registry.h` | Supports plugin registration. |
| `osquery/remote/enroll/enroll.h` | Provides remote/enrollment integration declarations included by this implementation. |

The module is consequently transport-focused. It relies on the distributed subsystem to define when retrieval and submission occur, and it relies on the TLS subsystem to define how requests are authenticated, serialized, retried, and transmitted.

## Data And State Model

The plugin maintains only two pieces of instance state:

| State | Source | Use |
| --- | --- | --- |
| `read_uri_` | `distributed_tls_read_endpoint` during `setUp()` | Destination for query retrieval. |
| `write_uri_` | `distributed_tls_write_endpoint` during `setUp()` | Destination for result submission. |

The request and response payloads are method-local. This keeps query data out of persistent plugin state and allows each operation to use the caller's current payload.

```mermaid
classDiagram
    class DistributedPlugin {
        <<interface>>
        +setUp() Status
        +getQueries(json) Status
        +writeResults(json) Status
    }
    class TLSDistributedPlugin {
        -read_uri_ string
        -write_uri_ string
        +setUp() Status
        +getQueries(json) Status
        +writeResults(json) Status
    }
    class TLSRequestHelper {
        +makeURI(endpoint) URI
        +go(serializer, uri, params, output, attempts) Status
    }
    class JSONSerializer {
        <<serializer>>
    }
    DistributedPlugin <|-- TLSDistributedPlugin
    TLSDistributedPlugin ..> TLSRequestHelper : uses
    TLSDistributedPlugin ..> JSONSerializer : selects
```

## Operational Considerations

- Both endpoint flags should be configured for the deployment's distributed-query service. Empty defaults do not identify a usable remote service.
- The read and write endpoints are independent, allowing deployments to separate query retrieval from result collection.
- Increasing the attempt limit can improve resilience to transient failures but can also increase request latency and remote load.
- Because result responses are ignored, operational diagnosis should use the returned status and the logging or observability provided by the remote transport and caller.
- Invalid result JSON is rejected locally, which avoids sending malformed payloads to the write endpoint.
- The module does not expose a separate response-validation policy for retrieved queries or submitted results.

## End-To-End Process

```mermaid
flowchart TD
    Configure["Configure TLS endpoints and attempt limit"] --> Initialize["Initialize TLSDistributedPlugin"]
    Initialize --> Register["Resolve registered distributed tls plugin"]
    Register --> Retrieve["Retrieve pending queries"]
    Retrieve --> Execute["Distributed query layer executes queries"]
    Execute --> Encode["Encode query results as JSON"]
    Encode --> Validate["Validate result JSON"]
    Validate --> Submit["Submit results over TLS or HTTPS"]
    Submit --> Complete["Return transport status"]
```

This process shows the module's boundary: it transports distributed-query inputs and outputs, while query execution and result generation remain outside Plugins Distributed.

## Limitations

The provided implementation does not define:

- A query scheduling algorithm.
- SQL execution behavior.
- Authentication or certificate configuration details.
- A schema for the remote service's query or result documents.
- Response-body handling for result submission.
- Custom retry delays or per-operation retry policies.

Those behaviors must be understood from the distributed-query caller, TLS transport implementation, and service configuration used by the deployment.
