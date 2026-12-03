# Time And Clock Interfaces

This sub-module covers the generated `sys/time.h` and `time.h` wrappers for Augeas Gnulib Linux X86 64. Its core components are `timeval`, `timespec`, `tm`, `tm_zone`, and `__time_t_must_be_integral`.

The wrappers preserve native declarations while conditionally supplying fallback time structures, C and C++ aliases, non-null annotations, and portability diagnostics. `timeval` represents seconds and microseconds; `timespec` represents seconds and nanoseconds; `tm` exposes broken-down calendar time; and the integral-type assertion enforces the POSIX expectation for `time_t`. `gettimeofday` uses the system implementation in the supplied configuration, while most replacement APIs are test- or feature-gated.

For the generated detailed analysis, see [Time And Clock Interfaces](../../../../time_and_clock_interfaces.md).