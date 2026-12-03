# Tools Ci Cve

## Overview

The Tools Ci Cve module is a continuous-integration utility that checks the third-party libraries recorded in an osquery manifest for known Common Vulnerabilities and Exposures (CVEs). It queries the National Vulnerability Database through `nvdlib`, reports findings, filters explicitly accepted CVEs, and can open one GitHub issue for each newly detected vulnerability.

The module is a command-line workflow rather than a long-running service. Its behavior is driven by a JSON manifest and command-line options, with optional NVD and GitHub credentials supplied as arguments or environment variables.

## Architecture Overview

The workflow has four principal stages:

1. Load and validate the third-party library manifest.
2. Resolve each eligible library to a version-specific or date-window CPE query.
3. Normalize, sort, display, and filter returned CVEs.
4. Optionally compare findings with recent GitHub issues and create issues for new vulnerabilities.

```mermaid
flowchart TD
    Manifest["Third-party library manifest"] --> Validate["Manifest validation"]
    Validate --> Select["Library selection and CPE metadata"]
    Select --> NVD["NVD CVE search"]
    NVD --> Normalize["CVE normalization and sorting"]
    Normalize --> Report["Console report"]
    Normalize --> Ignore["Ignored CVE filtering"]
    Ignore --> IssueCheck["Recent GitHub issue lookup"]
    IssueCheck --> Create["New GitHub issue creation"]
```

## Module Components

### GitHub API Integration

The [Github Api](github_api.md) sub-module provides authenticated issue listing and issue creation. It rate-limits requests to one request per five seconds, retries failed operations up to three times, and returns issue pages for duplicate detection.

### Third-Party Libraries Cves Scanner

The [Third-Party Libraries Cves Scanner](third_party_libraries_cves_scanner.md) sub-module owns the command-line entry point and the NVD search workflow. It interprets manifest records, handles version and date-based searches, applies ignored-CVE policy, and coordinates optional GitHub issue creation.

## End-to-End Processing

```mermaid
sequenceDiagram
    participant Runner as "CI runner"
    participant Scanner as "CVE scanner"
    participant NVD as "NVD API"
    participant GitHub as "GitHub API"

    Runner->>Scanner: Provide manifest and options
    Scanner->>Scanner: Validate manifest and select libraries
    Scanner->>NVD: Search CPE vulnerabilities
    NVD-->>Scanner: Return CVE records
    Scanner->>Scanner: Sort, normalize, and filter ignored CVEs
    Scanner-->>Runner: Print findings
    opt Issue creation enabled
        Scanner->>GitHub: List recent labeled issues
        GitHub-->>Scanner: Return paginated issues
        Scanner->>GitHub: Create issues for new CVEs
        GitHub-->>Scanner: Return creation status
    end
```

## Inputs and Configuration

The scanner requires `--manifest`, which must point to an existing JSON manifest accepted by `validateManifestFormat`. Optional selectors and credentials include:

- `--libraries`, a comma-separated subset of library names.
- `--api-key`, or the `NIST_API_KEY` environment variable, for NVD access.
- `--create-issues`, which enables GitHub issue synchronization.
- `--github-token`, or the `GITHUB_TOKEN` environment variable, when issue creation is enabled.
- `--source-repo` and `--dest-repo`, which select the issue lookup and issue creation repositories.
- `--debug`, which enables diagnostic output and retry messages.

The default source and destination repository values in the script are `osquery/osquery`. The scanner skips libraries listed in `libraries_without_cpe`, because those entries cannot be queried through the CPE-based NVD search used here.

## CVE Discovery Behavior

For a manifest entry with a `version`, the scanner queries a version-specific CPE and requests vulnerabilities marked as applicable. For an entry without a version, it uses the manifest `date` and searches publication windows in 120-day increments through the current date. This accommodates libraries whose version identity is represented by a source date.

NVD requests are retried up to three times. The scanner increases its inter-library delay after errors and gradually reduces that delay after successful requests. Returned records are sorted by CVE identifier and converted into the module's `CVE` value object, preserving the identifier, severity, English description, and source URL.

## Issue Synchronization

When issue creation is enabled, the scanner retrieves recent issues created by `github-actions[bot]`, limited to the last 180 days and the `cve`, `security`, and `libraries` labels. Pull requests are excluded. CVE identifiers are extracted from issue titles, and matching or ignored CVEs are not opened again.

New issues are created from oldest to newest so that newer findings appear nearer the top of the GitHub issue list. Each issue receives a title containing the library and CVE identifier, a body containing the NVD URL and description, and labels for severity, CVE, libraries, and security.

## Failure and Exit Behavior

The command exits with an error when the manifest is missing, invalid, or unavailable; when issue creation is requested without a GitHub token; or when all retries for GitHub issue listing or creation fail. A failed individual issue creation is counted, reported, and causes a non-zero final exit after processing continues. NVD lookup failures are logged and skipped after retry exhaustion.

## Operational Considerations

- NVD and GitHub calls are deliberately throttled, so a scan over many libraries can take time.
- Ignored CVEs remain visible in the report, but are excluded from issue creation.
- The scanner depends on manifest metadata such as vendor, product, version or date, and ignored CVEs; malformed metadata is expected to be rejected by manifest validation or by the subsequent lookup.
- Tokens and API keys should be supplied through CI secret storage rather than committed configuration.

## Source Components

The module is implemented by `tools/ci/scripts/cve/osquery/github_api.py` and `tools/ci/scripts/cve/third_party_libraries_cves_scanner.py`. The GitHub integration defines `GithubAPI` and `GithubIssueState`; the scanner defines `CVE` and the command-line execution flow.
