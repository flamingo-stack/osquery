# Locale Stdio Stdlib

The Locale Stdio Stdlib module is the macOS x86_64 Gnulib portability layer used by the Augeas dependency bundled with osquery. It provides generated replacements and compatibility declarations for three standard-library areas: locale metadata, stream I/O support, and random-state data structures.

This module is composed of generated headers rather than implementation source files. Its primary responsibility is compile-time portability: it includes the platform headers, supplies missing declarations when configured to do so, exposes system functions through Gnulib's C++ alias machinery, and emits diagnostics for APIs with known portability or safety concerns.

> The headers are marked `DO NOT EDIT! GENERATED AUTOMATICALLY!`. Changes should be made in the Gnulib/Augeas generation and configuration inputs, not in the generated files.

## Module Scope

The module contains three core components from the `augeas-gnulib-macos-x86_64` artifact:

| Header | Core component | Responsibility |
| --- | --- | --- |
| `lib/locale.h` | `locale::lconv` | Makes the locale conversion structure and locale-related declarations available through the system locale header. |
| `lib/stdio.h` | `stdio::obstack` | Provides the GNU stream-header compatibility surface, including the obstack declaration point and stream function aliases. |
| `lib/stdlib.h` | `stdlib::random_data` | Provides the standard-library compatibility surface and the random-state structure declaration point. |

The component names identify the declarations represented in the generated-header index. They should not be interpreted as osquery runtime classes or services.

## Architecture Overview

The generated headers sit between Augeas code and the native macOS headers. Each wrapper first handles special nested-include cases, then uses `include_next` to obtain the platform declaration, and finally adds Gnulib compatibility behavior under its own include guard.

```mermaid
flowchart TD
    Augeas["Augeas source"] --> LocaleHeader["Generated locale.h"]
    Augeas --> StdioHeader["Generated stdio.h"]
    Augeas --> StdlibHeader["Generated stdlib.h"]
    LocaleHeader --> NativeLocale["Native locale headers"]
    StdioHeader --> NativeStdio["Native stdio headers"]
    StdlibHeader --> NativeStdlib["Native stdlib headers"]
    LocaleHeader --> LocaleCompat["lconv and locale aliases"]
    StdioHeader --> StdioCompat["obstack and stream aliases"]
    StdlibHeader --> StdlibCompat["random_data and library aliases"]
    LocaleCompat --> CompiledAugeas["Compiled Augeas"]
    StdioCompat --> CompiledAugeas
    StdlibCompat --> CompiledAugeas
```

## Header Inclusion Model

All three files use a split include strategy:

1. A special invocation path handles nested inclusion requests such as `__need_FILE`, `__need_locale_t`, or `__need_system_stdlib_h`.
2. The normal path sets an internal “already including” marker.
3. `include_next` delegates to the next matching native header in the include search path.
4. The marker is removed before the generated header's own guard is evaluated.
5. Gnulib declarations, aliases, warnings, and compatibility macros are added only when their configuration predicates select them.

This structure prevents recursive inclusion while allowing the generated wrapper to coexist with platform headers and other generated wrappers.

```mermaid
sequenceDiagram
    participant A as Augeas source
    participant W as Generated wrapper
    participant N as Native macOS header
    participant C as Compiler
    A->>W: Include locale.h, stdio.h, or stdlib.h
    W->>W: Select special or normal include path
    W->>N: include_next native header
    N-->>W: Return platform declarations
    W->>W: Apply Gnulib aliases and portability checks
    W-->>C: Expose the combined declaration surface
```

## Locale Component

### `lconv`

The locale wrapper includes `stddef.h` and, for the configured macOS compatibility path, `xlocale.h`. The `lconv` structure is the standard carrier for numeric and monetary formatting conventions, including decimal separators, grouping rules, currency symbols, fractional digits, sign placement, and spacing.

The generated source contains a fallback `struct lconv` definition, but that definition is disabled in this configuration. Consequently, the active build relies on the native declaration while retaining the generated fallback as configuration evidence for platforms where the system structure is incomplete.

### Locale Functions

The active declarations expose the system implementations through Gnulib C++ aliases for:

- `localeconv`, returning the current locale's `struct lconv` data.
- `setlocale`, selecting or querying a process locale category.
- `newlocale`, creating a locale object from a category mask and locale name.
- `freelocale`, releasing a locale object.

The generated header also contains conditional declarations for `duplocale`; that compatibility branch is disabled in the supplied configuration. Replacement declarations are present as templates, but the active paths select system functions rather than `rpl_` implementations.

```mermaid
flowchart LR
    LocaleRequest["Locale operation"] --> LocaleHeader["locale.h wrapper"]
    LocaleHeader --> LocaleAlias["Gnulib C++ alias"]
    LocaleAlias --> NativeLocaleApi["Native locale API"]
    NativeLocaleApi --> LocaleData["lconv or locale_t data"]
```

## Stdio Component

### `obstack`

The stdio wrapper is a GNU-like `stdio.h`. The `obstack` core component corresponds to the obstack integration point. In the supplied generated configuration, the formatted obstack declarations are guarded by disabled feature predicates, so the header does not activate an obstack implementation. The `struct obstack` forward declaration remains part of the generated compatibility template.

### Stream and Formatting Surface

The active portions of the header primarily alias native functions through `_GL_CXXALIAS_SYS` or `_GL_CXXALIAS_SYS_CAST`. Examples include:

- Character and block I/O: `fgetc`, `getc`, `getchar`, `fputc`, `putc`, `putchar`, `fputs`, `fread`, and `fwrite`.
- Line-oriented input: `getdelim` and `getline`.
- Formatted output and input: `fprintf`, `fscanf`, `vfprintf`, `vprintf`, and `asprintf`.
- Error reporting and environment-sensitive test paths: `perror` is configured for the Augeas Gnulib test path.

Many other functions, including file opening, seeking, renaming, temporary-file handling, and several POSIX extensions, are represented by conditional branches that are inactive for this generated configuration. When `GNULIB_POSIXCHECK` is enabled, those branches can instead produce compiler warnings identifying portability risks.

The wrapper also carries format attributes such as `_GL_ATTRIBUTE_FORMAT_PRINTF` and `_GL_ATTRIBUTE_FORMAT_SCANF`. These let supported compilers validate variadic format arguments while preserving compatibility with system-specific format conventions.

```mermaid
flowchart TD
    StreamCall["Stream or formatted-I/O call"] --> StdioWrapper["Generated stdio.h"]
    StdioWrapper --> AliasSelect{{"Replacement or system alias?"}}
    AliasSelect -->|"System path"| NativeStream["Native stdio function"]
    AliasSelect -->|"Configured replacement"| ReplacementStream["Gnulib replacement function"]
    StdioWrapper --> FormatCheck["Compiler format attributes"]
    NativeStream --> StreamResult["I/O result and stream state"]
    ReplacementStream --> StreamResult
    FormatCheck --> CompileDiagnostic["Compile-time diagnostic"]
```

### Safety and Portability Diagnostics

The wrapper deliberately warns about APIs that are unsafe, size-limited, or inconsistently implemented when the corresponding checks are enabled. Notable examples are:

- `gets` is explicitly diagnosed as a security hole, with `fgets` identified as the safer alternative.
- `fseek` and `ftell` receive large-file warnings because their `long` offsets can be insufficient on 32-bit platforms; `fseeko` and `ftello` are the large-file alternatives.
- POSIX-sensitive functions such as `fopen`, `freopen`, `printf`, `vfprintf`, `vprintf`, `remove`, and `rename` can be marked with portability warnings.

These diagnostics affect compilation only. The module does not intercept or execute stream operations at runtime unless a separately selected Gnulib replacement is configured.

## Stdlib Component

### `random_data`

The stdlib wrapper includes the native `stdlib.h` and, where required by the platform, `unistd.h`. The fallback definition of `struct random_data` is retained in the generated source but disabled for this configuration. The active build therefore expects the platform or another included header to provide the structure when it is needed.

The structure models state for reentrant pseudo-random-number operations. Its documented fields include front and rear state pointers, the state table, generator type, degree, separation, and the end pointer. The component is a declaration-compatibility point rather than an osquery random-number service.

### General Standard-Library Compatibility

The generated header also configures declarations and aliases for a broad set of standard-library facilities. In the supplied configuration, active examples include:

- `canonicalize_file_name` and the configured `realpath` replacement path.
- Memory allocation aliasing for `malloc`.
- Multibyte conversion through `mbtowc`.
- Secure temporary-file creation through `mkstemp`.
- Environment manipulation in the Augeas Gnulib test path through `putenv`, `setenv`, and `unsetenv`.
- Wide-character conversion through `wctomb` in the test path.

The random-family functions and `struct random_data` fallback are conditional and inactive here. The header still contains their portability-check branches so the generated wrapper can be reused across configurations with different platform capabilities.

```mermaid
flowchart LR
    StdlibCall["Standard-library call"] --> StdlibWrapper["Generated stdlib.h"]
    StdlibWrapper --> NativeStdlibApi["Native stdlib API"]
    StdlibWrapper --> GnulibReplacement["Optional Gnulib replacement"]
    StdlibWrapper --> PortabilityWarning["Optional POSIX warning"]
    NativeStdlibApi --> Result["Return value or allocated resource"]
    GnulibReplacement --> Result
```

## Cross-Component Relationships

The three headers share the same portability mechanism rather than calling one another directly:

- `locale.h` depends on native locale declarations and `xlocale.h` for legacy macOS locale types.
- `stdio.h` depends on `stdarg.h`, `stddef.h`, and `sys/types.h` for `va_list`, size types, offsets, and stream-related types.
- `stdlib.h` depends on `stddef.h` and may use `unistd.h` for declarations that macOS exposes outside `stdlib.h`.
- All three reuse the Gnulib declaration macros for C linkage, C++ aliases, non-null annotations, and compiler warnings.

```mermaid
flowchart TD
    GnulibMacros["Shared Gnulib declaration macros"] --> Locale["locale.h"]
    GnulibMacros --> Stdio["stdio.h"]
    GnulibMacros --> Stdlib["stdlib.h"]
    Locale --> LocaleTypes["lconv and locale_t"]
    Stdio --> StdioTypes["FILE, va_list, obstack"]
    Stdlib --> StdlibTypes["size_t and random_data"]
    LocaleTypes --> AugeasBuild["Augeas macOS x86_64 build"]
    StdioTypes --> AugeasBuild
    StdlibTypes --> AugeasBuild
```

## Configuration Behavior

The generated files use preprocessor configuration to choose among three behaviors:

1. **System aliasing**: the wrapper declares a function signature and aliases it to the native implementation. This is the dominant behavior in the supplied files.
2. **Replacement aliasing**: a function is renamed to an `rpl_` implementation when a platform defect or missing API requires Gnulib to provide a replacement. The replacement branches are present but mostly disabled in the supplied macOS x86_64 output.
3. **Portability checking**: when `GNULIB_POSIXCHECK` is enabled, potentially non-portable APIs are undefined and redeclared with compiler warning attributes.

The macros support both C and C++. In C++, `GNULIB_NAMESPACE` can expose aliases in a namespace and `_GL_CXXALIASWARN` can warn when the unqualified system symbol is used. In C, the macros reduce to C-linkage declarations or inert compatibility declarations as appropriate.

## Build-Time and Runtime Flow

This module has no daemon, endpoint, persistent state, or direct runtime control flow. Its effective flow is compilation and linking:

```mermaid
flowchart TD
    Configure["Augeas and Gnulib configuration"] --> Generate["Generate macOS x86_64 headers"]
    Generate --> Include["Augeas includes wrapper"]
    Include --> Native["Include native macOS declarations"]
    Native --> Select["Select aliases, replacements, or warnings"]
    Select --> Compile["Compile Augeas"]
    Compile --> Link["Link against selected system or Gnulib symbols"]
    Link --> Runtime["Augeas runtime behavior"]
```

At runtime, locale, stdio, and stdlib behavior is supplied by the selected native library or by a Gnulib replacement only when configuration enabled that replacement. The generated headers themselves do not allocate memory, modify locale state, perform I/O, or generate random values.

## Portability Considerations

- **Do not edit generated headers directly.** Regeneration can overwrite local changes.
- **Treat locale state as process-sensitive.** Calls such as `setlocale` can affect formatting and conversion behavior beyond the immediate call site.
- **Prefer checked and size-aware I/O.** The generated diagnostics specifically call out `gets` and large-file limitations.
- **Respect ownership contracts.** Functions such as `asprintf`, `realpath`, and temporary-file helpers can return allocated or filesystem-backed resources that require the caller's cleanup policy.
- **Do not assume random APIs are portable.** The random-state declarations are conditional, and the generated file warns about random-family APIs when portability checking is enabled.
- **Use the target configuration as the authority.** A symbol present in the generated template is not necessarily active in this macOS x86_64 build; inspect the surrounding preprocessor conditions when diagnosing a compile or portability issue.

## Source Files

The generated source files represented by this module are:

- [`locale.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/locale.h)
- [`stdio.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/stdio.h)
- [`stdlib.h`](https://github.com/flamingo-stack/osquery/blob/main/libraries/cmake/source/augeas/gnulib/generated/macos/x86_64/lib/stdlib.h)

These links point to the generated macOS x86_64 compatibility headers in the osquery repository. The header comments identify the files as Gnulib-generated and provide the applicable GNU Lesser General Public License notice.

## Summary

Locale Stdio Stdlib is a compile-time compatibility boundary for the macOS x86_64 Augeas build. Its `lconv`, `obstack`, and `random_data` component entries describe the key declaration surfaces, while the surrounding generated headers normalize native declarations, C++ aliasing, replacement hooks, compiler attributes, and portability diagnostics. The module therefore helps the same Augeas code compile across differing system-header behaviors without introducing an independent osquery runtime subsystem.
