# Standard Library And Platform Types

This sub-module documents the generated `stdlib.h` and `sys/types.h` wrappers for Augeas Gnulib Linux X86 64. Its core regions are `random_data` and `rpl_ino_t`.

`random_data` models reentrant random-generator state when the relevant feature branch is enabled. `rpl_ino_t` provides an optional replacement for `ino_t` on configurations that need distinguishable Windows inode representations. Both regions are disabled by the supplied Linux X86 64 feature values, so native Linux types remain active.

The wrappers also normalize allocation, path, temporary-file, environment, conversion, and random APIs through system aliases, replacement declarations, and portability warnings.

For the generated detailed analysis, see [Standard Library And Platform Types](../../../../standard_library_and_platform_types.md).