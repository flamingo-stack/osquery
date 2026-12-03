# Locale And Stream I/O

This sub-module covers the generated `locale.h` and `stdio.h` wrappers for the Augeas Gnulib Linux X86 64 build. It exposes the `lconv` and `obstack` component regions while preserving native Linux and glibc declarations through `#include_next`.

The locale wrapper normalizes `struct lconv`, locale categories, locale lifecycle declarations, C++ aliases, and optional portability warnings. The standard-I/O wrapper supplies stream declarations, format attributes, line input, formatted output, non-null annotations, and safety diagnostics such as the warning against `gets()` and large-file guidance for `fseek()` and `ftell()`.

Most replacement branches are inactive in the supplied Linux X86 64 configuration; the system implementation remains authoritative. The `obstack` declarations are retained as a generated capability but are disabled in this configuration.

For the generated detailed analysis, see [Locale And Stream Io](../../../../locale_and_stream_io.md).