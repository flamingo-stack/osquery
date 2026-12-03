# Third Party Libraries Cves Scanner

The Third Party Libraries Cves Scanner is a command-line Python utility that checks the third-party libraries recorded in a JSON manifest for known vulnerabilities published by the National Vulnerability Database (NVD). It can operate in reporting-only mode or create GitHub issues for newly discovered CVEs.

The scanner supports libraries represented by a versioned CPE and libraries that must be searched by publication date. It validates the manifest before querying NVD, filters libraries without a usable CPE, honors ignored CVEs, applies retry and backoff behavior, and optionally deduplicates findings against existing open security issues.

## Scope And Responsibilities

The Third Party Libraries Cves Scanner is responsible for:

- Loading and validating a third-party library manifest.
- Selecting all manifest libraries or a caller-provided subset.
- Translating vendor, product, and version metadata into NVD CPE queries.
- Searching NVD in bounded publication-date windows when an exact version is unavailable.
- Retrying failed NVD requests with increasing delays.
- Normalizing NVD records into the local `CVE` data model.
- Separating ignored CVEs from actionable CVEs in console output.
- Optionally finding existing CVE issues and opening issues for new findings through `GithubAPI`.

It does not build libraries, patch dependencies, or determine remediation steps. Its output is a vulnerability inventory and, when enabled, a set of tracking issues.

## Architecture Overview

The scanner is a single executable script with two external service integrations: the NVD API through `nvdlib` and GitHub through `GithubAPI`.

```mermaid
flowchart TD
    Manifest["Third-party library manifest"] --> Validate["Manifest validation"]
    Validate --> Select["Library selection and filtering"]
    Select --> Query["NVD CPE queries"]
    Query --> Normalize["CVE normalization"]
    Normalize --> Report["Console report"]
    Normalize --> Ignore["Ignored CVE filtering"]
    Ignore --> Report
    Ignore --> Dedupe["Existing issue deduplication"]
    Dedupe --> Issues["Optional GitHub issues"]
    Nvd[nvdlib and NVD API] --> Query
    GitHub["GithubAPI and GitHub"] --> Dedupe
    GitHub --> Issues
```

### Runtime Components

| Component | Responsibility |
| --- | --- |
| Command-line parser | Defines the manifest, repository, authentication, filtering, and debug options. |
| Manifest loader | Reads JSON from the path supplied by `--manifest`. |
| Manifest API | Validates the loaded structure and supplies the `libraries_without_cpe` exclusion list. |
| NVD adapter | Calls `nvdlib.searchCVE` with either an exact CPE or a virtual CPE and date range. |
| `CVE` model | Stores the CVE identifier, severity, description, and source URL. |
| Report formatter | Prints actionable and ignored CVEs grouped by library. |
| `GithubAPI` integration | Reads recent open issues and creates issues for new findings when requested. |

## Command-Line Interface

The script requires a manifest path:

```bash
python3 tools/ci/scripts/cve/third_party_libraries_cves_scanner.py --manifest path/to/manifest.json
```

The available options are:

| Option | Required | Description |
| --- | --- | --- |
| `--manifest` | Yes | Path to the third-party libraries JSON manifest. |
| `--source-repo` | No | Repository whose existing issues are searched when issue creation is enabled. Defaults to `osquery/osquery`. |
| `--dest-repo` | No | Repository where new issues are created. Defaults to `osquery/osquery`. |
| `--create-issues` | No | Enables existing-issue lookup and creation of issues for new CVEs. |
| `--github-token` | No | GitHub token used for issue operations. If omitted, `GITHUB_TOKEN` is read from the environment when needed. |
| `--api-key` | No | NVD API key. If omitted, `NIST_API_KEY` is read from the environment. |
| `--debug` | No | Enables retry diagnostics. |
| `--libraries` | No | Comma-separated names limiting the scan to selected manifest entries. |

The `--source-repo` and `--dest-repo` options are intended to support testing and repository separation. They are only used when `--create-issues` is enabled.

## Input Validation And Library Selection

Execution follows these validation steps:

1. The script rejects an empty manifest argument.
2. It verifies that the supplied path exists.
3. It loads the file as JSON.
4. It passes the resulting object to `validateManifestFormat`.
5. It exits with an error if validation fails.
6. It optionally builds a selection list from `--libraries`.
7. It skips entries listed in `libraries_without_cpe`, because those entries cannot be queried through the scanner's CPE-based NVD strategy.

The scanner still loads the complete manifest even when a subset is requested. The subset is applied while iterating over manifest entries, so an unlisted library is skipped without an NVD request.

### Manifest Metadata Used By The Scanner

Each scanned library is expected to provide:

- `vendor`: CPE vendor component.
- `product`: CPE product component.
- `ignored-cves`: CVE identifiers that should be reported as ignored.
- Either `version` or `date`:
  - `version` enables an exact-version vulnerability query.
  - `date` enables a publication-date search for products without a usable version.

The exact structural rules are owned by `validateManifestFormat`. The scanner assumes validated entries contain the keys it accesses during iteration.

## NVD Query Strategies

The `getCVES` function selects one of two query modes.

### Exact-Version Queries

When a manifest entry has a `version`, the scanner creates a CPE in the following form:

```text
cpe:2.3:a:<vendor>:<product>:<version>:*:*:*:*:*:*:*
```

It passes this CPE to `nvdlib.searchCVE` with `isVulnerable=True`. This mode is intended to find vulnerabilities affecting the specific library version represented by the manifest.

### Publication-Date Queries

When no version is present, the scanner uses the manifest's `date` as the beginning of a publication-date search. It queries a virtual CPE without a version:

```text
cpe:2.3:a:<vendor>:<product>:*:*:*:*:*:*:*:*
```

The search advances in 120-day windows until the current time. This avoids depending on a version value that may be date-based or unavailable and accommodates the NVD API's bounded date-query behavior.

```mermaid
flowchart TD
    Start["Library metadata"] --> Version{"Version available?"}
    Version -->|"Yes"| Exact["Build exact-version CPE"]
    Exact --> ExactQuery["Search vulnerable matching CPE"]
    Version -->|"No"| Date["Read manifest date"]
    Date --> Window["Create 120-day publication window"]
    Window --> DateQuery["Search virtual CPE"]
    DateQuery --> More{"Current date reached?"}
    More -->|"No"| Window
    More -->|"Yes"| Results["Return NVD results"]
    ExactQuery --> Results
```

## Retry And Rate-Limit Handling

Each library query permits up to three attempts. If an NVD call raises an exception:

- Debug output identifies the library and retry attempt context when `--debug` is enabled.
- The attempt counter is incremented.
- The scanner waits for the current interval before retrying, unless the final attempt has been reached.
- The interval is doubled after a failed retry cycle.
- After three failed attempts, the library is skipped and processing continues.

The initial interval is six seconds without an NVD API key and one second when an API key is available. The key is taken from `--api-key` first, then from `NIST_API_KEY`; if neither exists, the NVD call receives `False` as its key value.

At the library-processing level, the scanner carries the interval forward. It sleeps for the excess interval before the next library after a previous error. Successful requests gradually reduce the interval, but never below the base interval.

```mermaid
flowchart TD
    Request["Start NVD request"] --> Success{"Request succeeds?"}
    Success -->|"Yes"| Return["Return results"]
    Success -->|"No"| Attempts{"Three attempts used?"}
    Attempts -->|"No"| Wait["Sleep and double retry interval"]
    Wait --> Request
    Attempts -->|"Yes"| Skip["Report failure and skip library"]
```

## CVE Normalization

NVD records are sorted by their identifier in descending order before conversion. For each record, severity is selected using the first available field in this order:

1. `v31severity`
2. `v30severity`
3. `v2severity`
4. `UNKNOWN` when no supported severity field exists

The scanner searches the record's descriptions for an English entry. If none is found, the `CVE` object stores `No description`. Each normalized object contains:

| Field | Meaning |
| --- | --- |
| `name` | CVE identifier, such as a value beginning with `CVE-`. |
| `severity` | Severity from the newest supported NVD representation. |
| `description` | English NVD description or `No description`. |
| `url` | NVD-provided record URL. |

The `CVE` class is intentionally a lightweight data container. It does not validate identifiers, calculate severity, or deduplicate records.

## Reporting And Ignored CVEs

If no CVEs are found for any selected library, the process exits successfully without printing the detailed report section.

When findings exist, the scanner prints CVEs grouped by library. It separates them into:

- Actionable CVEs, which are not in the combined ignored-CVE list.
- Ignored CVEs, which are retained for visibility but excluded from issue creation.

Ignored identifiers are collected from every processed library before the report is assembled. Consequently, the comparison is performed against one combined set-like list rather than a library-specific ignored list at reporting time. The output always includes the ignored section, even when it contains no entries.

```text
Found the following CVEs:
Library: example-library
	 Name: CVE-YYYY-NNNN	Severity: HIGH

The following CVEs have been ignored:
Library: example-library
	 Name: CVE-YYYY-MMMM	Severity: MEDIUM
```

## Optional GitHub Issue Workflow

Issue creation is disabled by default. With `--create-issues`, the scanner requires a GitHub token supplied by `--github-token` or `GITHUB_TOKEN`. If no token is available, it exits before creating issues.

The workflow is:

1. Construct `GithubAPI` with the source repository, destination repository, token, and debug setting.
2. Retrieve recent open issues filtered by the labels `cve`, `security`, and `libraries`.
3. Ignore pull requests returned in the issue collection.
4. Parse CVE identifiers from issue titles using the pattern that expects a trailing space followed by a `CVE-...` value.
5. Build a set of already opened CVE identifiers.
6. Iterate through each library's CVEs from oldest to newest.
7. Skip CVEs that are already open or explicitly ignored.
8. Create one issue per remaining CVE.

New issues use the title format below:

```text
Library <library name> has vulnerability <CVE identifier>
```

The issue body contains the NVD URL followed by the description. Labels include the lower-cased severity and the fixed labels `cve`, `libraries`, and `security`.

```mermaid
sequenceDiagram
    participant Scanner
    participant GitHubAPI
    participant GitHub
    Scanner->>GitHubAPI: Retrieve open issues with security labels
    GitHubAPI->>GitHub: Request recent open issues
    GitHub-->>GitHubAPI: Return issue batches
    GitHubAPI-->>Scanner: Return issue batches
    Scanner->>Scanner: Extract existing CVE identifiers
    Scanner->>GitHubAPI: Create issue for each new actionable CVE
    GitHubAPI->>GitHub: Submit issue and labels
    GitHub-->>GitHubAPI: Return creation result
    GitHubAPI-->>Scanner: Report success or exception
```

Issue creation errors are counted while processing continues. The final process status is unsuccessful if one or more issue creations fail, even when other issues are opened successfully. The completion message reports both counts.

## End-To-End Processing Flow

```mermaid
flowchart TD
    Args["Parse command-line arguments"] --> Path["Validate manifest path"]
    Path --> Load["Load JSON manifest"]
    Load --> Format["Validate manifest format"]
    Format --> Iterate["Iterate selected libraries"]
    Iterate --> Exclude["Skip libraries without CPE"]
    Exclude --> Search["Query NVD with retry handling"]
    Search --> Convert["Sort and normalize CVEs"]
    Convert --> Collect["Collect findings and ignored identifiers"]
    Collect --> Print["Print grouped report"]
    Print --> Create{"Issue creation enabled?"}
    Create -->|"No"| Exit["Exit successfully"]
    Create -->|"Yes"| Auth["Resolve GitHub token"]
    Auth --> Existing["Load existing open CVE issues"]
    Existing --> New["Create missing actionable issues"]
    New --> Status["Return issue creation status"]
```

## Failure Modes And Exit Behavior

| Condition | Behavior |
| --- | --- |
| Empty `--manifest` value | Prints an error and exits with status `1`. |
| Manifest path does not exist | Prints an error and exits with status `1`. |
| Invalid manifest structure | Prints an error and exits with status `1`. |
| NVD request fails three times | Prints a failure message, skips that library, and continues. |
| No CVEs are collected | Exits successfully. |
| Issue creation requested without a token | Prints `Missing github token` and exits with status `1`. |
| One or more issue creations fail | Continues processing, then exits with status `1`. |
| All requested issues are processed successfully | Prints the created count and exits successfully. |

The scanner does not fail the entire vulnerability scan solely because one library's NVD query fails. This makes the result useful for partial CI diagnostics, but callers should inspect the output for skipped libraries and retry warnings.

## Operational Considerations

### NVD Availability And Credentials

An NVD API key is optional, but the scanner chooses a longer base delay without one to reduce rate-limit pressure. For repeatable CI execution, provide a valid key through the command line or the `NIST_API_KEY` environment variable and avoid exposing the key in logs or process listings where possible.

### Repository Credentials

A GitHub token is needed only for issue creation. Read-only reporting does not require GitHub authentication because the `GithubAPI` path is not constructed in that mode.

### Library Filtering

Use `--libraries` to investigate a subset without querying every manifest entry. Names must match manifest keys exactly, and multiple names are separated by commas.

### Ignored Findings

Ignored CVEs remain visible in the report. This preserves auditability while preventing the issue-creation path from reopening intentionally suppressed findings.

## Maintenance Boundaries

Changes to this module should preserve the following boundaries:

- Keep manifest structure validation in `validateManifestFormat` rather than duplicating it in the scanner.
- Keep the list of libraries without usable CPEs in the manifest API's `libraries_without_cpe` collection.
- Keep NVD-specific request construction and retry behavior inside `getCVES`.
- Keep the normalized result shape stable for reporting and GitHub issue creation.
- Preserve the distinction between ignored findings and actionable findings.
- Treat the GitHub integration as optional so reporting can run without a GitHub token.

When adding support for another NVD severity schema, update the severity precedence deliberately so newer representations continue to take priority over older ones. When changing issue titles, also update `parseCVEFromTitle`; existing-issue deduplication depends on both formats remaining compatible.

## Summary

The Third Party Libraries Cves Scanner turns a validated dependency manifest into an NVD-backed vulnerability report. Its main path is manifest validation, selective CPE lookup, retry-aware NVD querying, CVE normalization, and grouped reporting. Its optional GitHub path adds authenticated deduplication and issue creation without making repository access a requirement for ordinary scans.
