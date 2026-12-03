# Osquery Process Posix

The Osquery Process Posix module provides the POSIX implementation of osquery's process lifecycle abstraction. It represents processes by native process identifiers, discovers the current and parent processes, starts worker and extension subprocesses, sends termination or diagnostic signals, and polls child state without blocking the caller.

Its implementation is concentrated in `osquery/process/posix/process.cpp` and is compiled for POSIX platforms. The module is an operating-system adapter: higher-level osquery process code can use `PlatformProcess` while this module translates those operations into POSIX system calls such as `fork`, `execve`, `execvp`, `kill`, `waitpid`, `getpid`, and `getppid`.

## Responsibilities

The Osquery Process Posix module has five primary responsibilities:

- **Process identity:** Wrap a native `pid_t` and expose the process identifier through `pid()`.
- **Process ownership:** Transfer process handles safely through move construction and move assignment, invalidating the source handle after transfer.
- **Lifecycle control:** Terminate processes immediately or gracefully, and notify a process when a resource limit is reached.
- **Process creation:** Start worker processes, extension processes, and test Python scripts through POSIX process creation and execution primitives.
- **Non-blocking observation:** Inspect child-process state with `waitpid` and `WNOHANG`, returning an osquery `ProcessState` value.

## Architectural Position

The module sits between the portable process abstraction and the POSIX operating system. The portable process interface supplies types and state values such as `PlatformPidType`, `PlatformProcess`, `ProcessState`, `PROCESS_EXITED`, and `PROCESS_STILL_ALIVE`. The POSIX implementation supplies the system-call behavior.

```mermaid
flowchart LR
    Caller["osquery process clients"] --> Abstraction["PlatformProcess abstraction"]
    Abstraction --> Posix["Osquery Process Posix"]
    Posix --> Syscalls["POSIX process and signal system calls"]
    Posix --> Environment["Inherited and modified environment"]
    Posix --> Executables["Worker, extension, or Python executable"]
    Syscalls --> Kernel["Operating-system process table"]
```

The implementation also uses shared osquery facilities:

- `osquery/process/process.h` supplies the process abstraction being implemented.
- `osquery/core/system.h` supplies environment helpers used for process markers and Python interpreter lookup.
- `osquery/logger/logger.h` supplies error logging for a failed worker launch.
- `osquery/utils/info/platform_type.h` supplies platform-specific type information.
- Boost string algorithms split test-script arguments and join them for diagnostics.

## Component Inventory

The module tree identifies one core component:

| Component | Location | Role |
| --- | --- | --- |
| `osquery.osquery.process.posix.process::sigaction` | `osquery/process/posix/process.cpp` | Represents the POSIX signal-action type used while resetting signal handlers in a newly forked extension process. |

Although `sigaction` is the indexed component, the file also defines the `PlatformProcess` operations that form the module's runtime behavior. The signal-action setup is especially important during extension launch because the child process must not inherit arbitrary signal handlers from the parent.

## Process Handle Semantics

A `PlatformProcess` stores one native process identifier in `id_`.

- The constructor records the supplied identifier.
- The move constructor transfers the identifier and sets the source to `kInvalidPid`.
- Move assignment performs the same transfer and invalidation.
- Equality and inequality compare native handles.
- The destructor does not implicitly terminate or reap the process.
- `pid()` returns the stored identifier.

This design makes ownership transfer explicit. Moving a process wrapper does not itself wait for, signal, or otherwise alter the operating-system process. Callers remain responsible for selecting an appropriate lifecycle operation.

```mermaid
stateDiagram-v2
    [*] --> ValidHandle
    ValidHandle --> InvalidHandle: move construction or move assignment
    ValidHandle --> ValidHandle: copy-independent comparison
    InvalidHandle --> [*]
    ValidHandle --> [*]: wrapper destruction
```

## Process Discovery

`getCurrentProcess()` calls `getpid()` and returns a new process wrapper. `getCurrentPid()` is a convenience operation that obtains the current wrapper and returns its identifier. `getLauncherProcess()` calls `getppid()` to represent the process that launched the current process.

These operations only identify processes. They do not verify that a parent process remains alive, and they do not establish a long-lived ownership relationship with the returned process.

## Termination and Signaling

The module exposes three signal-based controls:

- `kill()` sends `SIGKILL`, requesting immediate, non-catchable termination.
- `killGracefully()` sends `SIGTERM`, allowing the target process an opportunity to perform cleanup.
- `warnResourceLimitHit()` sends `SIGUSR1` as an application-level notification that a resource limit has been reached.

`kill()` and `killGracefully()` first check `isValid()`. An invalid process wrapper returns `false` without making a system call. For valid handles, both methods return whether `kill` reported success. `warnResourceLimitHit()` is a notification helper and does not expose the result of the underlying signal operation.

```mermaid
flowchart TD
    Request["Lifecycle request"] --> Valid{{"Valid process handle?"}}
    Valid -->|"No"| Reject["Return failure for terminating operations"]
    Valid -->|"Yes"| Select["Select SIGKILL, SIGTERM, or SIGUSR1"]
    Select --> Signal["Call POSIX kill"]
    Signal --> Result["Report success or continue with notification semantics"]
```

## Child-Process Status

`checkStatus(int& status)` performs a non-blocking `waitpid` call with `WNOHANG`. The method maps POSIX observations into osquery process states:

| POSIX observation | Returned state | Effect on `status` |
| --- | --- | --- |
| Invalid wrapper | `PROCESS_ERROR` | Not changed by the method before returning. |
| `waitpid` reports `ECHILD` | `PROCESS_EXITED` | Not populated from a child status. |
| Other negative `waitpid` result | `PROCESS_ERROR` | Set to `-1`. |
| `waitpid` returns `0` | `PROCESS_STILL_ALIVE` | Not changed. |
| Child exits or is signaled | `PROCESS_EXITED` | Set from `WEXITSTATUS(process_status)`. |
| Other state transition | `PROCESS_STATE_CHANGE` | Not changed. |

Because `WNOHANG` is used, status checks do not block while a child is still running. The implementation treats both normal exit and signal termination as `PROCESS_EXITED`. It uses `WEXITSTATUS` for the reported status in both cases, so callers should interpret the returned `ProcessState` together with the platform-specific meaning of the output value.

```mermaid
sequenceDiagram
    participant Caller as "Process client"
    participant Wrapper as "PlatformProcess"
    participant Kernel as "POSIX wait system"
    Caller->>Wrapper: checkStatus(status)
    Wrapper->>Kernel: waitpid(pid, WNOHANG)
    alt child still running
        Kernel-->>Wrapper: 0
        Wrapper-->>Caller: PROCESS_STILL_ALIVE
    else child state available
        Kernel-->>Wrapper: child status
        Wrapper-->>Caller: PROCESS_EXITED or PROCESS_STATE_CHANGE
    else wait error
        Kernel-->>Wrapper: error
        Wrapper-->>Caller: PROCESS_ERROR
    end
```

## Worker Launch Flow

`launchWorker` creates a child with `fork()`.

1. If `fork()` fails, the method returns an empty process pointer.
2. In the child, it sets `OSQUERY_WORKER` to the child PID.
3. The child calls `execve` with the requested executable path, argument vector, and inherited environment.
4. If execution fails, the child logs an error and exits with `EXIT_CATASTROPHIC`.
5. In the parent, the method returns a `PlatformProcess` wrapping the worker PID.

The environment marker lets the launched executable identify itself as an osquery worker. The parent does not wait during launch; it receives a handle that can later be monitored with `checkStatus` or controlled with the signal methods.

```mermaid
flowchart TD
    Start["launchWorker"] --> Fork["fork"]
    Fork -->|"Failure"| Empty["Return empty process pointer"]
    Fork -->|"Child"| Mark["Set OSQUERY_WORKER"]
    Mark --> Exec["execve worker executable"]
    Exec -->|"Success"| Worker["Worker replaces child image"]
    Exec -->|"Failure"| Log["Log launch failure"]
    Log --> Catastrophic["Exit with EXIT_CATASTROPHIC"]
    Fork -->|"Parent"| Handle["Return worker PID wrapper"]
```

## Extension Launch Flow

`launchExtension` also uses `fork()`, but the child is prepared for extension execution before calling `execve`.

The child performs these steps:

1. Sets `OSQUERY_EXTENSION` to its own PID.
2. Initializes a default `sigaction` structure with `SIG_DFL`, clears its flags, and empties its signal mask.
3. Iterates from `NSIG` down to zero and resets signal handlers with `sigaction`.
4. Builds an argument vector containing the executable path, optional `--verbose`, `--socket`, `--timeout`, and `--interval` options.
5. Executes the extension with the inherited environment.
6. Reports an error to standard error and exits if execution fails.

The signal reset prevents the extension from inheriting parent-process signal dispositions. The extension configuration is passed as command-line arguments rather than through environment variables.

```mermaid
flowchart TD
    Extension["launchExtension"] --> ForkExtension["fork"]
    ForkExtension -->|"Child"| Marker["Set OSQUERY_EXTENSION"]
    Marker --> Reset["Reset signal handlers to SIG_DFL"]
    Reset --> Arguments["Build extension arguments"]
    Arguments --> Execute["execve extension executable"]
    Execute -->|"Success"| ExtensionRuntime["Extension process runtime"]
    Execute -->|"Failure"| ExtensionError["Write error and exit"]
    ForkExtension -->|"Parent"| ExtensionHandle["Return extension PID wrapper"]
```

## Test Python Script Launch

`launchTestPythonScript` starts a Python test process when the `OSQUERY_PYTHON_INTERPRETER_PATH` environment variable is available.

- If the interpreter path is absent, it returns `nullptr`.
- The argument string is split on spaces with Boost.
- Empty argument tokens are omitted.
- The configured interpreter path is inserted as the first argument.
- The child calls `execvp` with the resulting argument vector.
- The parent returns a wrapper for the child PID.
- A failed `execvp` writes a diagnostic containing the interpreter path, arguments, and `errno`, then exits.

The argument parser is intentionally simple: splitting is based on spaces, so this implementation does not provide shell-style quoting or escaping semantics for the supplied argument string.

```mermaid
sequenceDiagram
    participant Caller as "Test caller"
    participant Process as "PlatformProcess"
    participant Env as "Environment"
    participant Child as "Forked child"
    participant Python as "Python interpreter"
    Caller->>Process: launchTestPythonScript(args)
    Process->>Env: Read OSQUERY_PYTHON_INTERPRETER_PATH
    alt interpreter path absent
        Env-->>Process: Not initialized
        Process-->>Caller: nullptr
    else interpreter path available
        Process->>Process: Split arguments and build argv
        Process->>Child: fork
        Child->>Python: execvp(interpreter, argv)
        Process-->>Caller: PID wrapper
    end
```

## Environment and Argument Contracts

| Operation | Environment contract | Argument contract |
| --- | --- | --- |
| Worker launch | Adds `OSQUERY_WORKER` in the child before execution; otherwise inherits `environ`. | Uses the caller-provided executable path and `argv`. |
| Extension launch | Adds `OSQUERY_EXTENSION` in the child before execution; otherwise inherits `environ`. | Supplies executable path, optional verbosity, socket, timeout, and interval options. |
| Python test launch | Reads `OSQUERY_PYTHON_INTERPRETER_PATH`; no child marker is added. | Splits the supplied string on spaces and invokes the configured interpreter. |

The `environ` pointer is declared externally and passed to `execve`, preserving the parent environment plus the child-specific marker. The environment helper from osquery is responsible for reading and setting variables; this module does not manage persistent configuration storage.

## Error Handling and Edge Cases

- A failed `fork()` returns an empty process pointer for worker and extension launches. The Python launch path returns the default null process pointer when `fork()` fails.
- `execve` and `execvp` should not return on success. Returning indicates an execution failure, which is logged or printed before the child exits.
- Invalid process wrappers are rejected by the terminating operations and by status checks.
- `ECHILD` is interpreted as an exited child, which supports callers that no longer have a waitable child relationship.
- The extension signal reset loops through the compile-time signal range represented by `NSIG`. On systems without that macro, the file defines a fallback value of `32`.
- The extension argument vector stores pointers to strings whose lifetimes extend through the immediate `execve` call. It terminates the vector with a null pointer as required by the POSIX execution interface.

## Build and Runtime Considerations

The module is POSIX-specific and depends on headers for signals, process waiting, and process identifiers. It is not a Windows implementation. Platform selection should therefore compile this source only for targets that provide the required POSIX process APIs.

At runtime, successful process creation depends on:

- Permission to call `fork` and execute the requested binary.
- A valid executable path.
- Correct argument-vector construction by the caller.
- Availability of the configured Python interpreter for test execution.
- A process relationship that permits `waitpid` to observe child state.

The module does not daemonize children, redirect standard streams, or apply resource limits itself. It only emits the resource-limit warning signal and relies on the receiving process to define its handling behavior.

## Source Reference

The implementation documented here is available in the repository source file [`osquery/process/posix/process.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/process/posix/process.cpp).
