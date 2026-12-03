# Github Api

The **Github Api** module provides the small HTTP client used by the CVE tooling to read recent GitHub issues from one repository and create issues in another. It centralizes repository endpoint construction, authentication, request pacing, pagination, retries, debug logging, and domain-specific failures.

The module is implemented in [`tools/ci/scripts/cve/osquery/github_api.py`](https://github.com/flamingo-stack/osquery/blob/main/tools/ci/scripts/cve/osquery/github_api.py). It uses the GitHub REST API through the third-party `requests` library.

## Purpose And Scope

The Github Api module supports two operations:

- **Issue creation:** Create an issue in the configured destination repository with a title, body, and label list.
- **Issue listing:** Retrieve recent issues from the configured source repository, filtered by creator, age, state, and optional labels.

It is intentionally narrow. It does not model issues, interpret CVE content, update existing issues, close issues, or manage repository metadata. Callers receive the HTTP response for successful creation and batches of decoded JSON objects for issue listing.

## Module Architecture

`GithubAPI` owns configuration and all HTTP interactions. `GithubIssueState` supplies the supported issue-state values, while the two exception classes convert exhausted retry loops into caller-visible failures.

```mermaid
flowchart TD
    CveTool["CVE Tooling"] --> Client["GithubAPI"]
    Client --> Post["POST Issue Endpoint"]
    Client --> Get["GET Issue Endpoint"]
    Client --> Pace["Five Second Request Pacing"]
    Client --> Retry["Three Attempt Retry Loops"]
    Client --> State["GithubIssueState"]
    Client --> CreateError["IssueCreationError"]
    Client --> ListingError["IssuesListingError"]
    Post --> Github["GitHub REST API"]
    Get --> Github
```

### Core Components

#### `GithubAPI`

The `GithubAPI` class stores the token, source and destination issue endpoints, request timing state, and debug setting. Its public operations are:

- `createIssue(title, content, labels)`: Creates a destination issue and retries unsuccessful responses.
- `getRecentOpenIssues(creator, state, labels)`: Lists filtered source issues in pages of up to 100 results.

Its internal request helpers apply pacing and authentication consistently for each HTTP method:

- `makePostRequest(url, data)` sends JSON using `requests.post`.
- `makeGetRequest(url, params)` sends query parameters using `requests.get`.
- `debugPrint(message)` emits a `DEBUG:` line only when debugging is enabled.

#### `GithubIssueState`

`GithubIssueState` is an enumeration with these values:

| Member | Wire Value | Meaning |
| --- | --- | --- |
| `Open` | `open` | Restrict results to open issues. |
| `Close` | `close` | Request the closed-state value as defined by this module. |
| `All` | `all` | Request issues regardless of state. |

The selected member is serialized through `state.value` when issue queries are built.

#### Exception Types

- `IssueCreationError` indicates that creating an issue returned a non-success status for all three attempts.
- `IssuesListingError` indicates that an issue-listing page failed three consecutive times.

Both exceptions are deliberately lightweight and carry a formatted failure message from the final HTTP response.

## Configuration And Endpoints

The constructor accepts:

| Argument | Type | Description |
| --- | --- | --- |
| `source_repo` | `str` | Repository name used for issue listing, normally in `owner/name` form. |
| `dest_repo` | `str` | Repository name used for issue creation, normally in `owner/name` form. |
| `github_token` | `str` | Token used for authenticated REST requests. |
| `debug` | `bool` | Enables request-attempt diagnostic output when true. |

The constructor turns repository names into the following endpoint shapes:

```text
https://api.github.com/repos/{source_repo}/issues
https://api.github.com/repos/{dest_repo}/issues
```

The source and destination are intentionally separate. This allows the CVE workflow to discover issues in one repository while filing results in another.

```mermaid
flowchart LR
    Config["Source Repository"] --> Source["Source Issue Endpoint"]
    Config2["Destination Repository"] --> Destination["Destination Issue Endpoint"]
    Source --> Listing["Issue Listing"]
    Destination --> Creation["Issue Creation"]
    Token["GitHub Token"] --> Listing
    Token --> Creation
```

## Authentication And Request Construction

Both request helpers send the GitHub v3 media type through the `Accept` header.

### POST Requests

`makePostRequest` sends:

- A JSON body supplied by the caller.
- `Authorization: token {token}`.
- The destination issue endpoint when called by `createIssue`.

The issue payload has this shape:

```json
{
  "title": "Issue title",
  "body": "Issue description",
  "labels": ["label-one", "label-two"]
}
```

### GET Requests

`makeGetRequest` sends:

- Query parameters supplied by the caller.
- Bearer authentication through the `requests` `auth` argument.
- The source issue endpoint when called by `getRecentOpenIssues`.

The module does not set an HTTP timeout, call `raise_for_status`, or transform response bodies for the caller. Status handling is performed by the higher-level operation methods.

## Request Pacing

Every GET and POST passes through the same pacing strategy:

1. Compute elapsed milliseconds from `last_request_time`.
2. If the elapsed time is less than 5,000 milliseconds, sleep for the remainder.
3. Record the current nanosecond timestamp.
4. Perform the HTTP request.

This enforces a minimum five-second interval between requests made through one `GithubAPI` instance. The timestamp is updated before the network operation, so the interval is measured from request start rather than response completion.

```mermaid
sequenceDiagram
    participant Caller
    participant Client as GithubAPI
    participant Clock
    participant Wait as Pacing Delay
    participant Api as GitHub REST API
    Caller->>Client: Request operation
    Client->>Clock: Read current time
    Client->>Wait: Sleep if interval is under five seconds
    Client->>Clock: Record request start time
    Client->>Api: Send authenticated HTTP request
    Api-->>Client: HTTP response
    Client-->>Caller: Return or process response
```

## Issue Creation Flow

`createIssue` builds a payload from the supplied title, content, and labels, then makes at most three attempts.

A response with status code `201` is considered successful and is returned unchanged. Any other status causes a debug message, a delay of `attempts * 5` seconds, and another attempt. After the third failed attempt, `IssueCreationError` is raised.

```mermaid
flowchart TD
    StartCreate["Start Issue Creation"] --> BuildPayload["Build Title Body And Labels"]
    BuildPayload --> Attempt["Increment Attempt"]
    Attempt --> PostIssue["Send POST Request"]
    PostIssue --> Created{{"Status Is 201?"}}
    Created -->|"Yes"| ReturnResponse["Return HTTP Response"]
    Created -->|"No"| LogFailure["Log Failure When Debugging"]
    LogFailure --> RetryLimit{{"Three Attempts Used?"}}
    RetryLimit -->|"No"| Backoff["Sleep Attempts Times Five Seconds"]
    Backoff --> Attempt
    RetryLimit -->|"Yes"| RaiseCreation["Raise IssueCreationError"]
```

### Creation Behavior

- The method does not inspect the returned issue JSON before returning it.
- Retryable and non-retryable HTTP statuses are treated identically.
- The final exception reports the final response status and reason.
- The token is not included in debug messages or exception text.

## Recent Issue Listing Flow

`getRecentOpenIssues` constructs a query for issues created or updated during the previous 180 days. Its default creator is `github-actions[bot]`, its default state is `GithubIssueState.Open`, and its default label filter is empty.

The query includes:

| Parameter | Default | Purpose |
| --- | --- | --- |
| `creator` | `github-actions[bot]` | Restricts results to issues created by the selected actor. |
| `since` | Current UTC time minus 180 days | Excludes older issues. |
| `per_page` | `100` | Uses GitHub's maximum page size. |
| `page` | `1` | Starts pagination at the first page. |
| `state` | `open` | Uses the selected `GithubIssueState` value. |
| `labels` | Omitted when empty | Adds an optional label filter. |

Each non-empty response is appended to `issues_batches`. If a response contains fewer than 100 issues, listing ends immediately. Otherwise, the page number is incremented and the next page is requested. An empty page also ends listing, which makes the method robust when the total count is an exact multiple of 100.

```mermaid
flowchart TD
    StartList["Start Issue Listing"] --> BuildQuery["Build 180 Day Query"]
    BuildQuery --> RequestPage["Request Current Page"]
    RequestPage --> StatusOk{{"Status Is 200?"}}
    StatusOk -->|"No"| LogPageFailure["Log Failure And Count Attempt"]
    LogPageFailure --> PageRetries{{"Three Attempts Used?"}}
    PageRetries -->|"No"| RetryPage["Sleep Attempts Times Five Seconds"]
    RetryPage --> RequestPage
    PageRetries -->|"Yes"| RaiseListing["Raise IssuesListingError"]
    StatusOk -->|"Yes"| Decode["Decode JSON Array"]
    Decode --> Empty{{"Page Is Empty?"}}
    Empty -->|"Yes"| ReturnBatches["Return Issue Batches"]
    Empty -->|"No"| Append["Append Page To Batches"]
    Append --> Full{{"Page Has 100 Issues?"}}
    Full -->|"No"| ReturnBatches
    Full -->|"Yes"| NextPage["Increment Page"]
    NextPage --> RequestPage
```

### Listing Return Shape

The method returns a list of page arrays rather than one flattened issue array:

```text
[
  [issue_from_page_1, issue_from_page_1],
  [issue_from_page_2, issue_from_page_2]
]
```

Callers that need a single sequence must flatten the batches themselves. The method assumes a successful response contains JSON that can be measured with `len` and appended as a page.

## Component Interaction

The following view shows the collaboration between the public methods, shared request helpers, and the HTTP library.

```mermaid
classDiagram
    class GithubAPI {
        -str github_token_
        -str source_repo_url
        -str dest_repo_url
        -int last_request_time
        -bool debug
        +debugPrint(message: str)
        +makePostRequest(url: str, data: dict)
        +makeGetRequest(url: str, params: dict)
        +createIssue(title: str, content: str, labels: list)
        +getRecentOpenIssues(creator, state, labels)
    }
    class GithubIssueState {
        <<enumeration>>
        Open
        Close
        All
    }
    class IssueCreationError {
        <<exception>>
    }
    class IssuesListingError {
        <<exception>>
    }
    class RequestsLibrary {
        <<external dependency>>
        post()
        get()
    }
    GithubAPI --> GithubIssueState : consumes state value
    GithubAPI --> IssueCreationError : raises after failed POST retries
    GithubAPI --> IssuesListingError : raises after failed GET retries
    GithubAPI --> RequestsLibrary : sends HTTP requests
```

## Failure And Retry Semantics

The module has two nested timing mechanisms:

1. The shared request helper waits until five seconds have elapsed since the previous request start.
2. The high-level operation waits five, ten, or fifteen seconds after failed attempts, depending on the attempt number.

Consequently, a retry can incur both the pacing delay before the request and the operation's backoff delay after the previous response.

| Operation | Success Condition | Maximum Attempts | Exhaustion Failure |
| --- | --- | --- | --- |
| `createIssue` | HTTP `201` | 3 | `IssueCreationError` |
| `getRecentOpenIssues` page | HTTP `200` | 3 per page | `IssuesListingError` |

Transport exceptions raised directly by `requests` are not caught by this module. They therefore propagate to the caller instead of being converted into one of the module-specific exceptions.

## Operational Considerations

### Security

- The GitHub token is retained in memory on the client instance.
- Authentication headers are constructed only at request time.
- Debug output includes repository URLs, page numbers, titles, status codes, and response reasons, but not the token.
- Callers should avoid putting secrets into issue titles, bodies, labels, or other debug-visible values.

### Time And Date Handling

The listing window is calculated with `datetime.utcnow()` and serialized as a UTC timestamp ending in `Z`. The module does not accept a caller-provided cutoff time, so repeat calls can produce slightly different `since` values.

### Mutable Default Argument

`getRecentOpenIssues` declares `labels=[]`. The implementation only reads the list length and does not mutate it, so the current behavior is safe, but callers should still pass an explicit list when applying labels for clarity.

### GitHub API Semantics

The module passes the enum's wire value directly to GitHub. In particular, consumers should verify the desired closed-state spelling when selecting `GithubIssueState.Close`, because the enum defines `close` rather than normalizing values at the request boundary.

## Typical Usage Pattern

A CVE workflow can configure one client, list candidate issues, and create a destination issue as needed:

```python
from osquery.tools.ci.scripts.cve.osquery.github_api import GithubAPI

client = GithubAPI(
    source_repo="source-owner/source-repository",
    dest_repo="destination-owner/destination-repository",
    github_token=token,
    debug=True,
)

pages = client.getRecentOpenIssues(labels=["CVE"])
response = client.createIssue(
    title="CVE report",
    content="Issue details",
    labels=["CVE"],
)
```

The example illustrates the public contract only. Repository names, token acquisition, issue deduplication, and handling of the returned response belong to the caller.

## Summary

The Github Api module is a focused integration boundary for the CVE automation scripts. It separates source issue discovery from destination issue creation, applies authenticated GitHub REST requests, protects the API with five-second pacing, handles page traversal, and exposes explicit failures after bounded retries. Its small surface area makes it straightforward to mock at the request-helper boundary when testing higher-level CVE workflows.
