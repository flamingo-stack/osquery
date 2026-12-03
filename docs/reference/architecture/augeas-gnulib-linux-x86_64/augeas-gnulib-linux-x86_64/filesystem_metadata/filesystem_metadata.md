# Filesystem Metadata

This sub-module covers the generated `sys/stat.h` wrapper for Augeas Gnulib Linux X86 64. Its core components are `stat` and `timespec`.

The wrapper imports native type, time, and status headers, then supplies portable file-kind predicates, permission constants, timestamp constants, C++ aliases, and conditional declarations for `stat`, `lstat`, `fstat`, directory operations, and timestamp updates. The `stat` interface fills a caller-owned `struct stat`; `timespec` supports nanosecond-resolution status timestamps such as `st_ctim` when the native ABI provides them.

The header is compile-time portability infrastructure. It does not enumerate files, collect metadata, or implement filesystem operations.

For the generated detailed analysis, see [Filesystem Metadata](../../../../filesystem_metadata.md).