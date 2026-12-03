# Osquery Remote

The Osquery Remote module provides the reusable HTTP and HTTPS transport layer used by osquery components that communicate with remote services. It is implemented in `osquery/remote/http_client.h` and centers on a Boost.Asio and Boost.Beast client with optional TLS, proxy support, timeouts, redirects, connection reuse, and certificate configuration.

The module exposes a small request and response abstraction around Boost.Beast types. The `Header` component is the request-header helper that lets callers add a name and value to an `HTTP_Request` through the stream insertion operator.

Source: [Osquery Remote HTTP client](https://github.com/flamingo-stack/osquery/blob/main/osquery/remote/http_client.h)

## Purpose and Scope

Osquery Remote is responsible for:

- Representing HTTP requests and responses with osquery-friendly wrappers.
- Parsing request URLs through `osquery::Uri` and exposing protocol, host, port, and request-target components.
- Executing HTTP methods including `GET`, `HEAD`, `POST`, `PUT`, and `DELETE`.
- Supporting plain TCP HTTP and TLS-wrapped HTTPS connections.
- Applying connection, certificate, cipher, proxy, redirect, keep-alive, and timeout options.
- Managing asynchronous network operations through Boost.Asio while presenting synchronous-looking method calls that return a `Response` value.
- Exposing response status, body, and headers without requiring callers to use Boost.Beast response internals directly.

The module does not define a remote service, API schema, authentication protocol, or serialization format. Those concerns belong to callers that construct requests and interpret response bodies.

## Architecture Overview

The public client is layered over transport, protocol, and URL abstractions. The `Client` owns the Asio execution objects and socket state. `HTTP_Request` and `HTTP_Response` adapt Boost.Beast messages, while `Header` provides a focused way to add request fields.

```mermaid
flowchart TD
    Caller["Osquery caller"] --> Request["HTTP_Request"]
    Caller --> Options["Client Options"]
    Request --> Uri["osquery::Uri"]
    Request --> Client["http::Client"]
    Options --> Client
    Client --> Resolver["Boost.Asio resolver"]
    Client --> Socket["TCP socket"]
    Client --> TLS["Optional OpenSSL TLS stream"]
    Client --> Beast["Boost.Beast HTTP messages"]
    Beast --> Response["HTTP_Response"]
    Response --> Caller
```

### Main Types

| Type | Responsibility |
| --- | --- |
| `http::Client` | Owns transport state and performs HTTP operations. |
| `http::Client::Options` | Configures security, routing, timeout, redirect, and connection behavior. |
| `HTTP_Request<T>` | Extends a Boost.Beast request with URI parsing and header helpers. |
| `HTTP_Response<T>` | Extends a Boost.Beast response with convenient status, body, and header access. |
| `HTTP_Request<T>::Header` | Stores one request header name and value for use with `operator<<`. |
| `HTTP_Response<T>::Headers` | Provides indexed and iterable response-header access. |
| `HTTP_Response<T>::Iterator` | Adapts Boost.Beast header iterators to string pairs. |

The module aliases the concrete request and response types as `Request` and `Response`, respectively. These aliases use Boost.Beast string-body messages.

## Request Construction

A request may be constructed with a URL string. The URL is parsed into an internal `osquery::Uri` instance. The request wrapper exposes the following derived values:

- `protocol()` returns the URI scheme, such as `http` or `https`.
- `remoteHost()` returns the host when one is present.
- `remotePort()` returns the explicit port as a string when the URI contains a positive port.
- `remotePath()` combines the path, query, and fragment when those parts are present.

The request URL can later be replaced through `uri(const std::string&)`, which supports rebuilding a request for a redirected destination.

### Adding Headers

`HTTP_Request<T>::Header` stores a header name and value. Passing it to `operator<<` calls the underlying Boost.Beast request `set` operation.

```cpp
osquery::http::Request request("https://example.invalid/data");
request << osquery::http::Request::Header("Accept", "application/json");
```

The `Header` type is intentionally small: it does not validate header semantics or encode values. Validation and content-specific conventions remain the caller's responsibility.

## Client Options

`Client::Options` uses a fluent setter style. A default instance starts with a non-TLS connection, no timeout, peer verification disabled, redirects disabled, keep-alive disabled, and no optional certificate, cipher, proxy, or remote endpoint values.

| Option | Effect |
| --- | --- |
| `ssl_connection(bool)` | Selects a TLS-wrapped connection when enabled. |
| `keep_alive(bool)` | Controls connection keep-alive behavior. |
| `follow_redirects(bool)` | Enables redirect handling. |
| `always_verify_peer(bool)` | Controls strict peer-verification behavior. |
| `timeout(int)` | Sets the network-operation timeout value. |
| `openssl_ciphers(string)` | Supplies an OpenSSL cipher configuration. |
| `openssl_options(long)` | Supplies OpenSSL option flags. |
| `openssl_verify_path(string)` | Sets the certificate verification path. |
| `openssl_certificate(string)` | Sets a server-certificate value. |
| `openssl_certificate_file(string)` | Sets a client certificate file. |
| `openssl_private_key_file(string)` | Sets a client private-key file. |
| `proxy_hostname(string)` | Selects a proxy host for connection establishment. |
| `remote_hostname(string)` | Overrides or supplies the remote hostname used by the client. |
| `remote_port(string)` | Overrides or supplies the remote port used by the client. |

The option object can be passed to the `Client` constructor or applied later with `setOptions`. The client compares the complete option state and records whether the new options differ, allowing connection setup to react to configuration changes.

## HTTP Operations

The client exposes one method for each supported HTTP operation:

- `get(Request&)`
- `head(Request&)`
- `post(Request&, body, content_type)`
- `put(Request&, body, content_type)`
- `delete_(Request&)`

`POST` and `PUT` each accept either a string reference or an rvalue string and optionally accept a content type. Every operation returns a `Response` by value.

The implementation separates public operations from the transport pipeline. Public methods prepare the request and delegate to internal operations such as `initHTTPRequest` and `sendHTTPRequest`. The latter selects or establishes the appropriate stream, sends the request, parses the response, and returns the wrapped result.

## Connection and TLS Lifecycle

The client owns a resolver, TCP socket, deadline timer, optional TLS stream, and error state. The connection lifecycle is organized as follows:

```mermaid
flowchart LR
    Start["HTTP operation"] --> Init["Initialize request"]
    Init --> Resolve["Resolve remote host"]
    Resolve --> Connect["Connect TCP socket"]
    Connect --> Secure{{"TLS enabled?"}}
    Secure -->|"No"| Write["Write HTTP request"]
    Secure -->|"Yes"| Handshake["Perform TLS handshake"]
    Handshake --> Write
    Write --> Read["Read HTTP response"]
    Read --> Complete["Build HTTP_Response"]
    Complete --> Close["Close or retain socket"]
```

When TLS is enabled, the plain TCP socket is converted into an OpenSSL-backed Asio stream. The header explicitly disables SSL 2, SSL 3, MD5, and deprecated OpenSSL interfaces before including the SSL headers. This establishes a conservative compile-time baseline for the transport implementation.

The client destructor calls `closeSocket`, so an instance does not leave its owned socket open after destruction. The implementation also contains Windows-specific initialization for Boost thread cleanup and includes `<mutex>` only on Windows for `std::call_once`.

## Asynchronous Operation and Timeout Handling

Although the public request methods return a response directly, network work is structured around asynchronous Boost.Asio callbacks. `callNetworkOperation` coordinates an asynchronous operation and a deadline timer. The operation-specific callbacks are:

- `resolveHandler` for DNS resolution.
- `connectHandler` for TCP connection completion.
- `handshakeHandler` for TLS negotiation.
- `writeHandler` for request transmission.
- `readHandler` for response reception.
- `timeoutHandler` for deadline expiration.
- `postResponseHandler` for final response and error processing.

The client stores a shared error code in `ec_`. Callback completion cancels the timer and records the relevant error through `cancelTimerAndSetError`. This gives each public method a single completion state to interpret after the asynchronous operation finishes.

For TLS responses, `postResponseHandler` treats a short-read condition as successful in the documented case where a remote server does not perform a TLS shutdown. This avoids rejecting an otherwise complete response solely because the peer closes without the expected TLS shutdown sequence.

```mermaid
sequenceDiagram
    participant Caller
    participant Client
    participant Resolver
    participant Server
    participant Timer
    Caller->>Client: get(request)
    Client->>Timer: Start operation deadline
    Client->>Resolver: Resolve host and port
    Resolver-->>Client: Resolved endpoints
    Client->>Server: Connect TCP socket
    Client->>Server: Optional TLS handshake
    Client->>Server: Write HTTP request
    Server-->>Client: Read HTTP response
    Client->>Timer: Cancel deadline
    Client-->>Caller: Return Response
```

If the timer wins the race, the timeout handler records the failure and the pending network operation is cancelled or closed through the client lifecycle helpers.

## Response Access

`HTTP_Response<T>` provides three convenience operations:

- `status()` returns the numeric HTTP result code.
- `body()` returns the response string body by constant reference.
- `headers()` returns a `Headers` view.

The `Headers` view supports both lookup by name and iteration. Lookup returns a string constructed from the underlying Boost.Beast field. Iteration yields string pairs containing the header name and value; the iterator also supports arrow access by returning a shared pair.

```cpp
osquery::http::Response response = client.get(request);
const auto status = response.status();
const auto& body = response.body();

for (const auto& header : response.headers()) {
  const auto& name = header.first;
  const auto& value = header.second;
}
```

The response wrapper preserves the underlying Boost.Beast message, so callers can use the convenience methods while the transport retains the parsed HTTP representation.

## Dependency Relationships

The module assembles several lower-level facilities rather than implementing its own socket or HTTP parser:

```mermaid
flowchart TD
    Remote["Osquery Remote"] --> Asio["Boost.Asio"]
    Remote --> Beast["Boost.Beast HTTP"]
    Remote --> OpenSSL["OpenSSL"]
    Remote --> URI["osquery::Uri"]
    Asio --> TCP["TCP resolver and socket"]
    Asio --> Timer["Deadline timer"]
    Beast --> Messages["HTTP request and response messages"]
    OpenSSL --> TLS["TLS stream and verification"]
    URI --> Components["Scheme, host, port, path, query, fragment"]
```

- **Boost.Asio** supplies the I/O context, resolver, TCP socket, deadline timer, and SSL stream integration.
- **Boost.Beast** supplies HTTP request, response, parser, serializer, and field handling.
- **OpenSSL** supplies TLS primitives and configuration controls.
- **`osquery::Uri`** supplies URI parsing used by request construction and redirected destinations.
- **Boost.Optional** represents URI and configuration values that may be absent.

The module tree identifies the broader osquery repository as the owner of this implementation. No upstream or downstream artifact relationship is recorded for this module in the supplied ecosystem facts.

## Security Considerations

Osquery Remote has several security-relevant controls:

1. **TLS selection** is explicit through `ssl_connection`. Callers that require encrypted transport must enable it and use an HTTPS endpoint appropriate to their policy.
2. **Peer verification** is configurable through `always_verify_peer`, along with verification-path and certificate options.
3. **Client authentication** can be configured with a client certificate file and private-key file.
4. **Cryptographic compatibility** is constrained at compile time by disabling SSL 2, SSL 3, MD5, and deprecated OpenSSL interfaces.
5. **Proxy routing** changes where the initial connection is established, so proxy configuration should be treated as part of the trust boundary.
6. **Redirects** are opt-in. Enabling them can cause a request to move to a different authority, so callers should consider credential and transport-policy implications.
7. **Metadata-service access** is represented by the `kInstanceMetadataAuthority` constant, which identifies the link-local cloud metadata address `169.254.169.254`.

The header does not define credential storage, response-body validation, retry policy, or authorization semantics. Callers must apply those controls at the appropriate layer.

## Error and Resource Behavior

The client keeps transport errors in `boost::system::error_code` and routes completion through callback handlers. Important operational behaviors include:

- A failed DNS lookup, connection, handshake, write, read, or timeout is surfaced through the shared client error state.
- Socket cleanup is centralized in `closeSocket` and invoked by the destructor.
- A changed option set is detected by comparing all stored option values, including optional strings and boolean flags.
- TLS shutdown behavior has a special short-read interpretation documented in `postResponseHandler`.
- The client is stateful: its socket, resolver, timer, TLS stream, and options belong to one `Client` instance.

Because the public methods accept a mutable `Request&`, callers should treat a request as an operation-scoped object and avoid concurrent mutation while an operation is in progress.

## Extension and Maintenance Guidance

When changing this module, preserve the boundaries between URL parsing, request construction, transport setup, and response adaptation.

- Add request metadata through `HTTP_Request<T>` rather than bypassing the wrapper at call sites.
- Keep transport cleanup paths safe for both plain and TLS sockets.
- Update timeout behavior consistently across resolve, connect, handshake, write, and read phases.
- Maintain parity between the reference and rvalue overloads of `POST` and `PUT`.
- Compare new client options in `Options::operator==` so `setOptions` correctly detects configuration changes.
- Keep OpenSSL compatibility restrictions near the includes, where they apply before dependent headers are compiled.
- Preserve the response header iterator contract: string name/value pairs for both range iteration and indexed lookup.

## Summary

Osquery Remote is a compact transport foundation for remote HTTP communication. Its central `Client` coordinates Boost.Asio networking, Boost.Beast HTTP messages, optional OpenSSL TLS, deadline handling, and socket lifecycle management. `HTTP_Request` adds URI-aware request construction and the `Header` helper, while `HTTP_Response` exposes status, body, and header access in an osquery-oriented interface.
