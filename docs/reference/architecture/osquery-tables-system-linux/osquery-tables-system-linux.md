# Osquery Tables System Linux

## Purpose

The Osquery Tables System Linux module implements Linux-specific virtual tables that expose operating-system state through osquery SQL. It reads kernel interfaces, system files, libc account databases, udev metadata, D-Bus systemd data, cryptsetup state, OpenSSL certificate bundles, SMBIOS records, and processor device nodes. The table generators convert those sources into `QueryData`, `TableRows`, or `Row` values consumed by the osquery query engine.

The module is Linux-specific and contains both broadly available tables, such as operating-system version and users, and capability-dependent tables, such as Intel model-specific registers, Intel Management Engine firmware, AppArmor profiles, software RAID, and shared memory.

## Architecture Overview

```mermaid
flowchart LR
    Query["osquery SQL query"] --> Generator["Linux table generator"]
    Generator --> Core["QueryContext and table APIs"]
    Generator --> Proc["proc and sysfs"]
    Generator --> Udev["udev device enumeration"]
    Generator --> Libc["Linux and POSIX libc APIs"]
    Generator --> Kernel["Linux ioctl and device nodes"]
    Generator --> Services["systemd D-Bus"]
    Generator --> Libraries["OpenSSL, blkid, LVM, cryptsetup"]
    Generator --> Rows["Query rows"]
    Core --> Rows
```

Each source adapter follows the same high-level pattern:

1. Inspect query constraints where the table supports targeted lookup.
2. Open or enumerate the relevant Linux interface.
3. Normalize native structures and text into osquery columns.
4. Log unavailable or malformed data without making the whole query fail when possible.
5. Return rows, often with empty values for optional platform data.

## Module Areas

| Area | Tables and implementation files | Primary source |
| --- | --- | --- |
| Security and trust | AppArmor profiles, certificate bundles, disk encryption, shadow passwords | securityfs, PEM/X.509, cryptsetup, shadow database |
| Storage | Block devices, disk encryption, Linux MD arrays | udev, blkid, LVM, `/proc/mdstat`, MD ioctls |
| Hardware inventory | PCI devices, USB devices, Intel ME, model-specific registers | udev, `pci.ids`, MEI, `/dev/cpu/*/msr` |
| Operating-system identity | OS version and system information | `/etc/os-release`, release files, `uname`, `/proc/cpuinfo`, SMBIOS |
| Services | systemd units | systemd manager D-Bus API |
| Accounts | Users, groups, user-to-group membership | `/etc/passwd`, NSS, `/etc/group`, namespace helpers |
| IPC and processes | Shared memory and process-open pipes | SysV shared-memory APIs and `/proc/<pid>/fd` |
| Package and repository metadata | APT source parsing | APT source-line and Deb822 parsers |

## Data Flow

```mermaid
flowchart TD
    Start["Table request"] --> Constraints["Read QueryContext constraints"]
    Constraints --> Source["Select Linux source"]
    Source --> Parse["Enumerate and parse native data"]
    Parse --> Normalize["Normalize fields and identifiers"]
    Normalize --> Optional["Handle unavailable optional capabilities"]
    Optional --> Result["Return rows to SQLite"]
```

## Security And Trust

### AppArmor Profiles

[`apparmor_profiles.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/apparmor_profiles.cpp) implements `AppArmorProfile` and reads profiles below `/sys/kernel/security/apparmor/policy/profiles`. It collects the profile name, attachment expression, enforcement mode, and profile digest. Linux 6.8 and later may expose `sha256`; older kernels are supported through a fallback to `sha1`. Nested profiles are traversed through each profile's `profiles` directory, and the returned `path` uses `//` to represent the parent-child profile relationship.

If AppArmor securityfs is unavailable, the generator returns no rows. Individual unreadable profiles are logged and skipped rather than preventing other profiles from being returned.

### Certificate Bundles

[`certificates.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/certificates.cpp) implements `CertificateInformation`. The generator reads either a user-supplied `path` constraint or the default bundle locations `/etc/pki/tls/certs/ca-bundle.crt` and `/etc/ssl/certs/ca-certificates.crt`. OpenSSL PEM parsing produces one row per X.509 certificate.

Rows include subject and issuer forms, common name, validity timestamps, signing and key algorithms, key strength, key usage, key identifiers, SHA-1 digest, serial number, CA status, and self-signed status. OpenSSL objects are wrapped in owning smart pointers so BIO, X.509 information stacks, and individual certificate records are released on all paths.

### Disk Encryption

[`disk_encryption.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/disk_encryption.cpp) implements `crypt_device` and `crypt_active_device`. It first queries the `block_devices` table, then uses libcryptsetup to determine whether each device is active or busy under device-mapper encryption.

Encryption state is propagated from parent block devices when a child has no direct cryptsetup status. Two maps cache the block-device tree and computed encryption rows, avoiding repeated traversal. The generator requires root privileges; otherwise it returns an empty result and logs at verbose level. The reported type combines the cryptsetup type, cipher, and cipher mode.

### Shadow Passwords

[`shadow.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/shadow.cpp) implements `spwd`. It serializes access to the shadow-password enumeration APIs, supports equality filtering by `username`, and reports password aging fields without exposing the password hash itself. Password state is classified as not set, locked, empty, or active, and the hash algorithm identifier is extracted from the standard dollar-delimited prefix.

## Storage And Filesystems

### Block Devices

[`block_devices.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/block_devices.cpp) implements the block-device table around udev enumeration. For every block device it reports the device node, parent, size, logical block size, SCSI model and vendor, filesystem type, UUID, and label.

blkid performs safe probing of superblocks. When a device is identified as an LVM physical volume, libdevmapper and LVM metadata are used to map logical-volume child nodes back to the physical volume. Some metadata, especially LVM information, is unavailable without root privileges.

### Linux MD Arrays

[`md_tables.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/md_tables.h) defines the data model for Linux software RAID. `MDStat` contains personalities, arrays, and unused devices. `MDDevice` records array status, RAID level, usable size, member drives, drive health, recovery or resync actions, reshape and check progress, and bitmap information. `MDInterface` abstracts MD driver ioctls and `/proc/mdstat` parsing, enabling the production `MD` implementation and test doubles to share the same contract.

### APT Sources

[`apt_sources.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/apt_sources.h) defines `AptSource`, which stores a source name, base URI, and cache filename components. The parser API supports traditional APT source lines and Deb822 blocks. Cache filename construction is kept separate from parsing so callers can consistently derive package-cache paths from normalized source components.

## Hardware Inventory

### PCI Devices

[`pci_devices.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/pci_devices.h) defines `PciVendor`, `PciModel`, and the in-memory `PciDB`. [`pci_devices.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/pci_devices.cpp) loads the first usable `pci.ids` file from the supported system locations, parses vendor, model, and subsystem records, and combines that database with udev PCI attributes.

The resulting table reports slot, driver, class and subclass information, numeric identifiers, vendor and model descriptions, and subsystem descriptions. Malformed or missing database records degrade individual fields rather than invalidating all device rows.

### USB Devices

[`usb_devices.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/usb_devices.cpp) enumerates the udev `usb` subsystem. It maps udev properties into vendor and model identity, release version, serial, class, subclass, protocol, bus address, port, and removable status. Rows are emitted only when both USB address and port are available.

### Intel Management Engine

[`intel_me.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/intel_me.cpp) implements the Intel ME information table using `/dev/mei0`. It opens the MEI device, negotiates the supported interface with an ioctl, sends the firmware-version command, and returns a dotted major, minor, hotfix, and build version. Missing drivers, inaccessible device nodes, unsupported protocol versions, and short reads produce no row.

### Model-Specific Registers

[`model_specific_register.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/model_specific_register.cpp) implements `msr_record_t` and scans numeric processor directories under `/dev/cpu`. It reads selected MSRs for turbo state, turbo ratio, platform information, performance status and control, feature control, and RAPL power and energy values.

The `turbo_disabled` field is treated as a bit flag; other values use masks defined for each register. Access requires the MSR kernel module and normally root privileges. A processor is still represented when individual registers are unavailable.

## Operating-System Identity

### OS Version

[`os_version.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/os_version.cpp) implements `utsname` and parses `/etc/os-release`, with compatibility handling for `/etc/redhat-release` and `/etc/gentoo-release`. Standard release keys are mapped to osquery columns, version identifiers are split into major, minor, and patch values, and `uname` supplies the architecture.

The implementation initializes safe defaults such as `Unknown`, zero version components, and `posix`. It supports namespace execution through the platform table-container helper when a namespace constraint is present.

### System Information

[`system_info.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/system_info.cpp) implements `utsname` for host identity and hardware facts. It combines fully qualified and local hostnames, host UUID, CPU brand and topology, physical memory, machine type, microcode, and SMBIOS system and board records. On x86-64 it consults the `cpuid` table for the CPU product name.

SMBIOS parsing supplies vendor, model, version, serial, and board fields. Lenovo systems receive a model/version normalization because their firmware places those values differently. Missing SMBIOS data leaves hardware fields empty rather than failing the query.

## Service Discovery

### systemd Units

[`systemd_units.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/systemd_units.cpp) implements the systemd-units table through the system bus. `ListUnitsMethodHandler::Unit`, declared in [`listunitsmethodhandler.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/dbus/methods/listunitsmethodhandler.h), models the response from `org.freedesktop.systemd1.Manager.ListUnits`.

The generator creates one row per unit with identity, description, load and active states, follow relationship, object path, and job information. It then queries `FragmentPath`, `SourcePath`, `User`, and `UnitFileState` using the corresponding systemd interfaces. Failure to read the optional `User` property is tolerated; failures for other properties are logged.

```mermaid
sequenceDiagram
    participant Query as "osquery query"
    participant Table as "systemd units table"
    participant Bus as "system D-Bus"
    participant Manager as "systemd manager"
    Query->>Table: Request unit rows
    Table->>Bus: Connect to system bus
    Table->>Manager: ListUnits
    Manager-->>Table: Unit metadata
    loop each unit
        Table->>Manager: GetStringProperty
        Manager-->>Table: Property value
    end
    Table-->>Query: Normalized unit rows
```

## Accounts And Membership

### Users

[`users.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/users.cpp) implements `passwd`. By default it reads `/etc/passwd` directly, avoiding remote LDAP or NSS requests. The `include_remote=1` constraint switches to reentrant passwd APIs and includes remote account sources. Equality constraints on `uid` or `username` limit local and remote lookups. Rows include numeric and signed identifiers, username, description, home directory, shell, and an `include_remote` indicator.

The generator supports namespace execution and marks the namespace-related field consistently with the other Linux account tables.

### Groups

[`groups.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/groups.cpp) enumerates groups through reentrant group APIs, deduplicates group IDs, and supports equality filtering by `gid`. It reports the group name, unsigned and signed GID values, and namespace metadata. Namespace constraints use the same platform table-container mechanism as the users and OS-version tables.

### User Groups

[`user_groups.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/user_groups.cpp) implements `passwd` as a membership view. It resolves users by constrained UID or enumerates local passwd entries, then delegates membership expansion to the shared user-and-group utility. This keeps user identity resolution separate from group membership construction.

## IPC And Process Descriptors

### Shared Memory

[`shared_memory.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/shared_memory.cpp) uses `shmctl` with `SHM_INFO` and `SHM_STAT` to enumerate System V shared-memory segments. Rows include segment ID, owner and creator IDs, accessor and creator PIDs, access/detach/change timestamps, permissions, size, attachment count, destruction status, and lock status.

A kernel without shared-memory support produces an empty result. User-name resolution is intentionally represented by numeric IDs in the emitted fields.

### Process Open Pipes

[`process_open_pipes.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/process_open_pipes.cpp) scans process descriptors through the shared process filesystem helpers. It identifies anonymous pipes from `/proc/<pid>/fd` descriptions and named FIFOs from filesystem metadata, groups endpoints by inode, and reports reader/writer partners when they can be established.

The internal `pipe_info` model retains PID, file descriptor, access mode, inode, and pipe type. Unconnected pipes are returned without partner fields; identical descriptors and same-direction pairs are suppressed.

## Operational Considerations

### Privileges And Optional Interfaces

Many tables are designed to return partial, useful results when a kernel feature, driver, service, or file is absent. Operators should expect empty rows or empty columns when:

- securityfs, AppArmor, systemd, MEI, MSR, SMBIOS, or shared-memory support is disabled;
- the process lacks access to device nodes or encrypted-volume metadata;
- a distribution stores release, certificate, or PCI database files in a nonstandard location;
- a native record is malformed or disappears during enumeration.

The block-device, disk-encryption, MSR, and Intel ME tables are especially sensitive to privileges and kernel modules.

### Query Constraints

Constraint-aware tables should be queried with equality predicates when possible. The users, groups, shadow, certificates, and OS-version implementations use constraints to avoid unnecessary enumeration. For certificates, constraining `path` is also the way to inspect a non-default bundle. For disk encryption, the table currently obtains its input from the complete `block_devices` result because parent-child propagation depends on the full device graph.

### Relationship To Shared Osquery Infrastructure

The module relies on shared osquery core table types such as `QueryContext`, `QueryData`, `TableRows`, `Row`, and constraint collections. It also uses filesystem helpers for safe file and directory access, SQL table composition for dependent tables, namespace execution helpers for account and OS tables, and common conversion utilities for splitting, joining, and numeric parsing.

The module does not publish a standalone library API. Its externally visible contract is the set of Linux table names, columns, constraint behavior, and runtime privilege requirements registered by the surrounding osquery build.

## Source Map

The implementation files documented here are:

- [`apparmor_profiles.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/apparmor_profiles.cpp)
- [`apt_sources.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/apt_sources.h)
- [`block_devices.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/block_devices.cpp)
- [`certificates.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/certificates.cpp)
- [`dbus/methods/listunitsmethodhandler.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/dbus/methods/listunitsmethodhandler.h)
- [`disk_encryption.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/disk_encryption.cpp)
- [`groups.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/groups.cpp)
- [`intel_me.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/intel_me.cpp)
- [`md_tables.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/md_tables.h)
- [`model_specific_register.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/model_specific_register.cpp)
- [`os_version.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/os_version.cpp)
- [`pci_devices.h`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/pci_devices.h)
- [`pci_devices.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/pci_devices.cpp)
- [`process_open_pipes.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/process_open_pipes.cpp)
- [`shadow.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/shadow.cpp)
- [`shared_memory.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/shared_memory.cpp)
- [`system_info.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/system_info.cpp)
- [`systemd_units.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/systemd_units.cpp)
- [`usb_devices.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/usb_devices.cpp)
- [`user_groups.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/user_groups.cpp)
- [`users.cpp`](https://github.com/flamingo-stack/osquery/blob/main/osquery/tables/system/linux/users.cpp)
