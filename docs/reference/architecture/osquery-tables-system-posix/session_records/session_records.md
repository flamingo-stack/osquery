# Session Records

The Session Records sub-module contains the current-login and historical-login table generators. Both consume POSIX `utmpx` records, normalize native login types, and expose identity, terminal, host, process, and timestamp fields.

## Historical Login Records

`last.cpp` implements `genLastAccess`. On macOS it opens the WTMPX database in reverse chronological order with `setutxent_wtmp(0)` and `getutxent_wtmp`. On other supported platforms it selects `_PATH_WTMP`, initializes the standard iterator, and reads records with `getutxent`. FreeBSD avoids the explicit `utmpxname` call used by other non-macOS platforms.

Only `USER_PROCESS` and `DEAD_PROCESS` records become rows. The helper `genLastAccessForRow` maps the native structure into:

- `username`: recorded user name
- `tty`: terminal line
- `pid`: associated process identifier
- `type`: native `ut_type` value
- `type_name`: normalized name such as `user-process` or `dead-process`
- `time`: seconds from the native `ut_tv` timestamp
- `host`: remote or source host

Unknown native types receive an empty `type_name`. The iterator is closed with the platform-appropriate `endutxent` function after enumeration.

## Current Login Records

`logged_in_users.cpp` implements `genLoggedInUsers`. It protects the process-wide `utmpx` iterator with `utmpxEnumerationMutex`, selects `_PATH_UTMPX`, and enumerates entries through `setutxent` and `getutxent`.

Entries with PID 1 are skipped because they represent the system initializer rather than an interactive login. Remaining entries produce:

- `user`, `tty`, `host`, `time`, and `pid` from the native record
- `type` from `kLoginTypes`, with `unknown` for values outside the known map

The map uses portable names such as `boot_time`, `login`, `user`, and `dead`. `RUN_LVL` and `ACCOUNTING` are excluded on FreeBSD at compile time.

## Relationship Between The Generators

```mermaid
flowchart LR
    LastQuery["Historical Login Query"] --> Wtmp["WTMPX Enumeration"]
    Wtmp --> LastFilter["User and Dead Process Filter"]
    LastFilter --> LastRows["Historical Session Rows"]
    CurrentQuery["Current Login Query"] --> Lock["utmpx Enumeration Mutex"]
    Lock --> Utmp["UTMPX Enumeration"]
    Utmp --> InitFilter["Skip PID 1"]
    InitFilter --> CurrentRows["Current Session Rows"]
```

## Portability And Safety

The two functions share the `utmpx` data model but intentionally use different source files and field names. Callers should not assume that historical and current-login schemas are interchangeable. Enumeration state is global in the underlying C APIs, so the mutex in the current-login path is important for concurrent access. The historical path follows its platform-specific API lifecycle and closes the iterator before returning.
