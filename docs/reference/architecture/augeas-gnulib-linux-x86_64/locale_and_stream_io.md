# Locale And Stream Io

Locale And Stream Io is a generated GNU Libc portability-header module for the Linux x86_64 Augeas gnulib build. It adapts the standard C locale and buffered-stream interfaces to gnulib's portability model while preserving the host platform's declarations and implementations.

The module contains two generated header components:

- `lib/locale.h`, represented by `lconv`, for locale categories, locale conversion, and per-locale operations.
- `lib/stdio.h`, represented by `obstack`, for standard stream declarations, formatted I/O metadata, line-oriented input, and portability diagnostics.

These files are compatibility wrappers rather than application-level services. They participate primarily during preprocessing and compilation. Most enabled declarations alias directly to the underlying system headers; replacement declarations and warnings are selected by generated feature macros and build-time configuration.

## Scope And Position

The module belongs to the `augeas-gnulib-linux-x86_64` generated dependency set. Its immediate inputs are the platform C library headers and gnulib configuration macros. Its outputs are normalized declarations, C++ aliases, compiler attributes, and optional portability warnings consumed by code that includes the generated headers.

```mermaid
flowchart LR
    BuildConfig["Augeas gnulib build configuration"] --> LocaleHeader["Generated locale.h wrapper"]
    BuildConfig --> StdioHeader["Generated stdio.h wrapper"]
    SystemLocale["System locale.h and xlocale.h"] --> LocaleHeader
    SystemStdio["System stdio.h, stdarg.h, and sys/types.h"] --> StdioHeader
    LocaleHeader --> Consumer["Augeas and dependent C or C++ translation units"]
    StdioHeader --> Consumer
```

## Component Inventory

| Component | Generated file | Responsibility | Active behavior in this build |
| --- | --- | --- | --- |
| `lconv` | `libraries/cmake/source/augeas/gnulib/generated/linux/x86_64/lib/locale.h` | Supplies the locale conversion interface and related locale declarations | Uses the system `struct lconv` and system locale functions through gnulib C++ aliases |
| `obstack` | `libraries/cmake/source/augeas/gnulib/generated/linux/x86_64/lib/stdio.h` | Groups the stdio portability surface, including the obstack-related declaration area | The obstack formatted-output block is disabled; the header still supplies active standard stream declarations and diagnostics |

The component names identify the generated code regions selected by the documentation pipeline. They do not imply that Locale And Stream Io implements a runtime obstack allocator or locale engine.

## Architecture Overview

The wrappers use a layered include strategy. The generated header first handles special recursive-inclusion cases, then uses `include_next` to obtain the platform header. It adds gnulib definitions only after the system declarations are available.

```mermaid
flowchart TD
    TranslationUnit["Translation unit"] --> WrapperGuard["Generated include guard"]
    WrapperGuard --> IncludeNext["include_next system header"]
    IncludeNext --> PlatformTypes["Platform FILE, locale_t, lconv, and scalar types"]
    PlatformTypes --> GnulibMacros["C and C++ compatibility macros"]
    GnulibMacros --> FunctionAliases["System aliases or replacement declarations"]
    FunctionAliases --> Diagnostics["Optional portability warnings"]
    Diagnostics --> TranslationUnit
```

### Include And Guard Strategy

Both generated headers use a two-stage guard around `include_next`:

1. They set an internal `_GL_ALREADY_INCLUDING_*` marker.
2. They include the next header with the same logical name, allowing the system header to be found after the generated include directory.
3. They clear the marker and establish the gnulib guard.
4. They add portability declarations only once.

The locale wrapper also handles the `__need_locale_t` and recursive locale-header convention. The stdio wrapper handles `__need_FILE`, `__need___FILE`, and recursive stdio inclusion. These paths prevent the wrapper from injecting aliases while the system header is still defining its fundamental types.

## Locale Processing

The `locale.h` wrapper imports `stddef.h` and, where configured, `xlocale.h` for platform locale types. It defines a fallback value for `LC_MESSAGES` when the platform does not provide that POSIX category.

The `lconv` region deliberately does not replace the platform's `struct lconv` in this generated Linux x86_64 configuration. The fallback structure is present as disabled code, so the host definition remains authoritative. The structure conceptually contains numeric and monetary formatting metadata such as decimal separators, grouping rules, currency symbols, fractional-digit counts, sign placement, and spacing rules.

```mermaid
flowchart TD
    LocaleInclude["Include generated locale.h"] --> SystemLocaleTypes["Load system locale types"]
    SystemLocaleTypes --> LconvSelection{{"Platform lconv usable?"}}
    LconvSelection -->|"yes"| SystemLconv["Use system struct lconv"]
    LconvSelection -->|"no in alternate generation"| FallbackLconv["Use gnulib fallback definition"]
    SystemLconv --> LocaleFunctions["localeconv, setlocale, newlocale, duplocale, freelocale"]
    FallbackLconv --> LocaleFunctions
    LocaleFunctions --> LocaleConsumer["Locale-aware caller"]
```

### Locale Functions

The generated declarations cover these interfaces:

- `localeconv()` returns the active locale's numeric and monetary formatting description.
- `setlocale()` selects or queries the process locale.
- `newlocale()` creates a locale object for selected categories.
- `duplocale()` duplicates a locale object when that interface is enabled by the generated configuration.
- `freelocale()` releases a locale object when that interface is enabled by the generated configuration.

For this build, the visible declarations use `_GL_CXXALIAS_SYS`, meaning the gnulib namespace alias resolves to the system implementation. `_GL_CXXALIASWARN` can emit guidance when code uses the global system symbol directly in configurations that enable those diagnostics. The replacement declarations are retained as generated capability branches but are inactive here.

### Locale Portability Controls

The wrapper uses several compile-time controls:

- `GNULIB_NAMESPACE` enables C++ namespace wrappers.
- `IN_AUGEAS_GNULIB_TESTS` enables selected test-oriented declarations and aliases.
- `GNULIB_POSIXCHECK` enables warnings for interfaces with portability caveats.
- `HAVE_RAW_DECL_*` indicates whether the raw system declaration is available before a warning is installed.
- `_GL_ARG_NONNULL` annotates required non-null arguments for supported compilers.

These controls change declarations and diagnostics, not the runtime locale state. Locale state remains owned by the C library and the caller's locale-management code.

## Stream And Stdio Processing

The `stdio.h` wrapper imports `stdarg.h`, `stddef.h`, and `sys/types.h` before adding gnulib portability logic. This ensures that `va_list`, `size_t`, `off_t`, and `ssize_t` are available for stream and formatted-I/O declarations.

The active stream surface includes system aliases for character I/O, line input, bulk input and output, formatted output, formatted input, dynamic formatted strings, and diagnostic output. In this generated configuration, most replacement branches are disabled, so the system implementation remains in use.

```mermaid
flowchart LR
    StreamCaller["Stream caller"] --> InputPath["fgetc, fgets, fread, getc, getchar, getline"]
    StreamCaller --> OutputPath["fputc, fputs, fwrite, putc, putchar, puts"]
    StreamCaller --> FormatPath["fprintf, vfprintf, vprintf, asprintf"]
    StreamCaller --> DiagnosticPath["perror"]
    InputPath --> SystemStdio["System stdio implementation"]
    OutputPath --> SystemStdio
    FormatPath --> SystemStdio
    DiagnosticPath --> SystemStdio
    SystemStdio --> StreamResult["Bytes, characters, allocated text, or status"]
```

### Active Interfaces

The generated declarations establish or alias the following notable functions:

- `fgetc()`, `getc()`, and `getchar()` read one character.
- `fgets()` reads a bounded line fragment into caller-provided storage.
- `fread()` reads a specified number of fixed-size elements.
- `fputc()`, `putc()`, `putchar()`, `fputs()`, and `puts()` write characters or strings.
- `fwrite()` writes a specified number of fixed-size elements.
- `fprintf()`, `vfprintf()`, `vprintf()`, and `asprintf()` provide formatted output.
- `fscanf()` provides formatted input from a stream.
- `getline()` and `getdelim()` dynamically grow a caller-owned buffer while reading input.
- `perror()` reports the current `errno` value with an optional prefix when the test configuration requests the replacement declaration.

The header also explicitly warns against `gets()` when a raw declaration is available. This is a security and standards safeguard: callers should use bounded input such as `fgets()` instead.

### Large-File Diagnostics

The generated code contains portability logic for `fseek()` and `ftell()` versus `fseeko()` and `ftello()`. The large-file warning path explains that `long`-based interfaces can impose a 4 GB limitation on some 32-bit platforms. The Linux x86_64 target is not itself a 32-bit target, but the wrapper retains the cross-platform diagnostic policy so the same gnulib header model can be reused safely.

The warning behavior depends on `GNULIB_POSIXCHECK`, the selected gnulib modules, and `_GL_NO_LARGE_FILES`. It does not replace stream positioning functions in the active generated configuration.

## The Obstack Component

The `obstack` component is the stdio header's obstack-related region. It forward-declares `struct obstack` only inside a disabled conditional block, and its `obstack_printf()` and `obstack_vprintf()` declarations are also disabled in this generated output.

Consequently, Locale And Stream Io does not provide an active obstack API in this configuration. The component is still documented because it is part of the generated module inventory and because the surrounding header preserves the portability template for builds that enable those gnulib modules.

```mermaid
flowchart TD
    ObstackRegion["Obstack region in generated stdio.h"] --> FeatureGate{{"Obstack module enabled?"}}
    FeatureGate -->|"no in this build"| NoObstack["No active obstack declarations"]
    FeatureGate -->|"yes in another generation"| ObstackDeclarations["obstack_printf and obstack_vprintf aliases"]
    NoObstack --> StandardStdio["Other active stdio declarations remain available"]
    ObstackDeclarations --> StandardStdio
```

## Declaration And Alias Model

The wrappers centralize portability behavior in reusable macros:

- `_GL_FUNCDECL_SYS` declares a system-provided function.
- `_GL_FUNCDECL_RPL` declares a gnulib replacement function with an `rpl_` prefix.
- `_GL_CXXALIAS_SYS` exposes a system function through `GNULIB_NAMESPACE` in C++ builds.
- `_GL_CXXALIAS_RPL` exposes a replacement through the same namespace model.
- `_GL_CXXALIAS_SYS_CAST` handles platform signatures that differ in details such as `va_list` representation.
- `_GL_CXXALIASWARN` and `_GL_WARN_ON_USE` provide compiler diagnostics for portability traps.
- `_GL_ARG_NONNULL` communicates non-null parameter requirements to supported compilers and analyzers.

```mermaid
flowchart TD
    HeaderRequest["Header request"] --> CapabilityBranch["Generated capability branch"]
    CapabilityBranch --> SystemBranch["System declaration available"]
    CapabilityBranch --> ReplacementBranch["Replacement required"]
    CapabilityBranch --> WarningBranch["POSIX portability check"]
    SystemBranch --> SysAlias["_GL_CXXALIAS_SYS"]
    ReplacementBranch --> RplAlias["_GL_CXXALIAS_RPL"]
    WarningBranch --> CompilerWarning["_GL_WARN_ON_USE"]
    SysAlias --> CallerView["Portable caller-facing declaration"]
    RplAlias --> CallerView
    CompilerWarning --> CallerView
```

## Compile-Time Data Flow

Locale And Stream Io has no persistent runtime data store. Its effective data flow is compile-time declaration selection followed by normal C library execution:

1. A translation unit includes `locale.h` or `stdio.h` through the generated include path.
2. The wrapper selects the system-header path and prevents recursive alias expansion during special include requests.
3. Build macros determine whether a system alias, replacement declaration, or warning is emitted.
4. The compiler type-checks calls using the resulting declarations and attributes.
5. At runtime, locale operations consult C library locale state, while stream operations use `FILE` objects and system buffering.

```mermaid
sequenceDiagram
    participant Source as "Translation unit"
    participant Wrapper as "Generated wrapper"
    participant Config as "Feature macros"
    participant Compiler as "Compiler"
    participant CLib as "System C library"
    Source->>Wrapper: Include locale.h or stdio.h
    Wrapper->>Config: Evaluate platform and gnulib branches
    Config-->>Wrapper: Select aliases, replacements, or warnings
    Wrapper-->>Compiler: Provide declarations and attributes
    Compiler-->>Source: Type-check calls
    Source->>CLib: Execute locale or stream operation
    CLib-->>Source: Return locale data, stream data, or status
```

## Portability And Safety Considerations

- Treat these headers as generated artifacts. The file comments explicitly state that they must not be edited manually.
- Include the generated wrapper through the configured include path rather than bypassing it with an arbitrary system-header path.
- Do not assume that every branch visible in the generated file is active. Many branches are controlled by literal feature results such as `0`, `1`, `IN_AUGEAS_GNULIB_TESTS`, and `GNULIB_POSIXCHECK`.
- Prefer bounded input functions. The wrapper intentionally marks `gets()` as unsafe.
- Use `fseeko()` and `ftello()` when large-file portability matters, subject to the project's selected gnulib modules and platform configuration.
- Preserve the non-null contracts represented by `_GL_ARG_NONNULL` when calling interfaces such as `getline()`, `getdelim()`, `fgets()`, and formatted-I/O functions.
- Remember that `asprintf()` allocates memory through the C library. Callers must follow the ownership contract of the returned buffer.
- Locale objects created by `newlocale()` or duplicated by `duplocale()` require matching lifecycle management through `freelocale()` when those interfaces are used.

## Build And Maintenance Notes

The source paths show that this module is generated specifically for the Linux x86_64 Augeas gnulib variant. Other architecture and operating-system variants in the module tree may generate different header contents, feature selections, or fallback definitions. Comparisons between variants should therefore focus on the selected portability behavior rather than assuming byte-for-byte equivalence.

When changing the underlying gnulib configuration, inspect both generated headers together. Locale type availability can affect declarations that use `locale_t`, while stdio type availability can affect interfaces that use `FILE`, `off_t`, `ssize_t`, and `va_list`. Regenerate the artifacts through the project build process instead of editing `locale.h` or `stdio.h` directly.

## Summary

Locale And Stream Io is the generated boundary between Augeas gnulib consumers and the Linux x86_64 C library's locale and stream interfaces. The `lconv` region preserves the system locale representation and aliases locale operations, while the `obstack` region records a disabled optional extension alongside an active, broadly portable stdio surface. Its main value is compile-time portability: consistent include handling, C++ aliasing, non-null annotations, format attributes, and targeted diagnostics without introducing a separate runtime subsystem.
