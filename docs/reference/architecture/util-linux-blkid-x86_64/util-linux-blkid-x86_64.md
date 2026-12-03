# Util Linux Blkid X86 64

The Util Linux Blkid X86 64 module is the x86 64-bit generated interface to `libblkid`, the util-linux library used to identify block devices. It provides opaque handles and function declarations for discovering filesystem metadata, resolving device tags, inspecting partition tables, and reading storage topology.

This module is an interface-only component. The header defines the binary-facing types, constants, and operations; the implementation of those operations is supplied by the linked util-linux `libblkid` library. The interface reports version `2.35.2`, dated `20-May-2020`.

## Purpose and Scope

The Util Linux Blkid X86 64 module gives native x86 64 osquery components a stable C-compatible boundary for block-device inspection. Its responsibilities are organized into two complementary APIs:

- **High-level cache API:** Maintains discovered device records, iterates devices and tags, resolves identifiers, and verifies cached information.
- **Low-level probe API:** Opens or attaches to a device, selectively probes superblocks, partition tables, and topology, then exposes results as typed metadata or `NAME=value` pairs.

The module does not mount filesystems, alter partition tables, or provide a command-line interface. It can request a metadata wipe through the underlying library, but that operation is explicitly exposed as a low-level action and should be treated as destructive unless used in dry-run mode.

## Architecture Overview

The header is a C and C++ compatible ABI boundary. Each major subsystem owns an opaque handle, while the implementation retains the platform-specific state behind that handle.

```mermaid
flowchart LR
    Consumer["osquery Consumer"] --> Header["Util Linux Blkid X86 64 Header"]
    Header --> Cache["Cache API"]
    Header --> Probe["Low-Level Probe API"]
    Cache --> Library["libblkid 2.35.2"]
    Probe --> Library
    Library --> Device["Block Device Metadata"]
    Library --> Partition["Partition Metadata"]
    Library --> Topology["Storage Topology"]
```

The module's x86 64 generated path is:

```text
libraries/cmake/source/util-linux/generated/x86_64/include/blkid/blkid.h
```

The x86 64 qualifier identifies the generated include variant used when compiling for the x86 64 target. The public concepts are shared with other architecture variants, but this document describes only the x86 64 interface represented by the supplied header.

## Component Model

The nine core components are opaque structures. Callers use the corresponding pointer typedefs and must interact with instances through the exported functions rather than accessing fields directly.

| Component | Handle Role | Main Operations |
| --- | --- | --- |
| `blkid_struct_cache` | `blkid_cache` | Load, probe, verify, garbage-collect, and release cached device information |
| `blkid_struct_dev` | `blkid_dev` | Represent one discovered device and expose its device name |
| `blkid_struct_dev_iterate` | `blkid_dev_iterate` | Iterate cached devices, optionally filtered by a search type and value |
| `blkid_struct_partition` | `blkid_partition` | Read partition identity, position, type, flags, and logical or primary status |
| `blkid_struct_partlist` | `blkid_partlist` | Hold detected partitions and their partition table |
| `blkid_struct_parttable` | `blkid_parttable` | Describe the partition-table type, identifier, offset, and parent relationship |
| `blkid_struct_probe` | `blkid_probe` | Configure and execute low-level device, superblock, partition, and topology probes |
| `blkid_struct_tag_iterate` | `blkid_tag_iterate` | Iterate `type=value` tags attached to a device |
| `blkid_struct_topology` | `blkid_topology` | Expose alignment and logical or physical sector characteristics |

The interface also defines `blkid_loff_t` as a signed 64-bit type for offsets and sizes, allowing device geometry and partition positions to be represented consistently on x86 64 systems.

## High-Level Cache API

The cache API is intended for workflows that need device identity without manually configuring each probe.

### Cache Lifecycle

- `blkid_get_cache` loads or creates a cache, optionally using a specified filename.
- `blkid_probe_all`, `blkid_probe_all_new`, and `blkid_probe_all_removable` populate or refresh device information for different discovery scopes.
- `blkid_gc_cache` removes stale cache entries.
- `blkid_put_cache` releases the cache handle.

Device lookup uses `blkid_get_dev`. The flags define whether the library should only find an existing record, create a missing record, verify the record against the device, or perform the normal create-and-verify behavior:

| Flag | Meaning |
| --- | --- |
| `BLKID_DEV_FIND` | Look up an existing cached device and return no result when absent |
| `BLKID_DEV_CREATE` | Create an empty device record when absent |
| `BLKID_DEV_VERIFY` | Check that the cached record still matches the device |
| `BLKID_DEV_NORMAL` | Combine create and verify behavior |

### Device Iteration

`blkid_dev_iterate_begin` creates an iterator over cache entries. `blkid_dev_set_search` can restrict iteration by a search type and value. Repeated calls to `blkid_dev_next` return devices until iteration completes, and `blkid_dev_iterate_end` releases the iterator.

`blkid_dev_devname` returns the device name associated with a `blkid_dev`. Device-number helpers translate a `dev_t` into a device name or identify the whole-disk device associated with a device number.

### Tag Resolution

The cache API supports both direct tag inspection and identifier resolution:

- `blkid_tag_iterate_begin`, `blkid_tag_next`, and `blkid_tag_iterate_end` enumerate tags on a device.
- `blkid_dev_has_tag` tests for a particular tag.
- `blkid_find_dev_with_tag` finds a cached device matching a tag.
- `blkid_get_tag_value` retrieves a tag value for a named device.
- `blkid_get_devname` resolves a token and value to a device name.
- `blkid_evaluate_tag` and `blkid_evaluate_spec` evaluate identifiers or device specifications and may initialize a cache as needed.
- `blkid_parse_tag_string` splits a tag expression into its type and value.

Tag and device-name strings may be encoded or normalized with `blkid_encode_string` and `blkid_safe_string` before being returned to callers or used in another interface.

## Low-Level Probe API

The low-level API gives callers explicit control over what is inspected and how results are returned.

### Probe Lifecycle

A probe can be created with `blkid_new_probe` or initialized directly from a filename with `blkid_new_probe_from_filename`. `blkid_probe_set_device` attaches a file descriptor and specifies an offset and size. The probe exposes the attached descriptor, device number, whole-disk status, size, offset, sector size, and sector count.

Probe state is controlled with the following operations:

- `blkid_reset_probe` resets the probe state.
- `blkid_probe_reset_buffers` clears internal probe buffers.
- `blkid_probe_hide_range` hides a byte range from probing.
- `blkid_free_probe` releases the probe.

A typical probe must be released even when no metadata is found. The opaque handle is owned by the caller after successful construction.

### Probe Execution Modes

The execution functions differ in how broadly they inspect the device:

- `blkid_do_probe` performs an ordinary probe step.
- `blkid_do_safeprobe` performs a probe while avoiding ambiguous or unsafe interpretations where supported by the library.
- `blkid_do_fullprobe` performs a full probe pass.
- `blkid_probe_step_back` moves the probe state backward when the caller needs to revisit an earlier step.

Results are exposed as `NAME=value` entries. `blkid_probe_numof_values` reports the number of values, `blkid_probe_get_value` retrieves a value by index, `blkid_probe_lookup_value` retrieves one by name, and `blkid_probe_has_value` tests for presence. The returned data pointer and length are owned by the probe and should be consumed according to the library's lifetime rules.

## Superblock Probing

Superblock probing identifies filesystem and other storage metadata. The caller enables or disables the feature with `blkid_probe_enable_superblocks` and chooses the fields to report with `blkid_probe_set_superblocks_flags`.

The default field set, `BLKID_SUBLKS_DEFAULT`, requests filesystem label, UUID, type, and a secondary type where available. Additional flags can request raw label or UUID, usage, version, magic information, or acceptance of a bad checksum.

| Flag Group | Examples | Purpose |
| --- | --- | --- |
| Identity | `BLKID_SUBLKS_LABEL`, `BLKID_SUBLKS_UUID` | Read human-readable and unique filesystem identifiers |
| Raw Identity | `BLKID_SUBLKS_LABELRAW`, `BLKID_SUBLKS_UUIDRAW` | Preserve raw identifier values |
| Classification | `BLKID_SUBLKS_TYPE`, `BLKID_SUBLKS_SECTYPE`, `BLKID_SUBLKS_USAGE` | Report filesystem type and usage classification |
| Diagnostics | `BLKID_SUBLKS_VERSION`, `BLKID_SUBLKS_MAGIC`, `BLKID_SUBLKS_BADCSUM` | Report version, signature details, and checksum behavior |

The filter API narrows or inverts the superblock search using `blkid_probe_filter_superblocks_type` and `blkid_probe_filter_superblocks_usage`. Filters can be reset or inverted with `blkid_probe_reset_superblocks_filter` and `blkid_probe_invert_superblocks_filter`. The supported usage categories are filesystem, RAID, crypto, and other.

`blkid_known_fstype` checks whether a filesystem type is known, while `blkid_superblocks_get_name` enumerates known superblock definitions.

## Partition Probing

Partition probing is enabled with `blkid_probe_enable_partitions`. The caller can reset or invert partition-type filters and can apply a named type filter with `blkid_probe_filter_partitions_type`.

The partition flags control how much partition data is collected:

- `BLKID_PARTS_FORCE_GPT` requests GPT interpretation where applicable.
- `BLKID_PARTS_ENTRY_DETAILS` requests detailed partition-entry information.
- `BLKID_PARTS_MAGIC` includes partition signature information.

After probing, `blkid_probe_get_partitions` returns a partition list. The list API provides the number of partitions, the associated partition table, lookup by index or partition number, and lookup by device number.

Partition records expose:

- Name and UUID.
- Numeric partition number and type.
- Start offset and size as `blkid_loff_t` values.
- Type string and flags.
- Whether the partition is logical, extended, or primary.

Partition-table records expose the table type, table identifier, byte offset, and parent partition. `blkid_known_pttype` checks whether a partition-table type is recognized, and `blkid_partitions_get_name` enumerates known partition-table names.

## Topology Probing

Topology probing is enabled with `blkid_probe_enable_topology`. Once enabled, `blkid_probe_get_topology` returns a topology handle with storage geometry information:

- Alignment offset.
- Minimum I/O size.
- Optimal I/O size.
- Logical sector size.
- Physical sector size.

These values help consumers interpret device alignment and distinguish the logical interface presented to software from the physical storage characteristics underneath it.

## End-To-End Probe Flow

The following flow shows how a consumer can progress from a device path to structured filesystem, partition, and topology metadata.

```mermaid
flowchart TD
    Start["Device Path or File Descriptor"] --> Create["Create Probe"]
    Create --> Attach["Attach Device Range"]
    Attach --> Configure["Enable Superblocks, Partitions, or Topology"]
    Configure --> Filters["Apply Optional Type and Usage Filters"]
    Filters --> Execute["Run Probe"]
    Execute --> Values["Read NAME=value Results"]
    Execute --> Parts["Read Partition List"]
    Execute --> Geometry["Read Topology Geometry"]
    Values --> Release["Reset or Free Probe"]
    Parts --> Release
    Geometry --> Release
```

A consumer that needs only common filesystem identity can enable superblocks and read values such as label, UUID, type, or usage. A storage inventory workflow can additionally enable partitions and topology, then traverse the returned partition list and topology handle.

## Cache And Probe Relationship

The cache and probe APIs solve different layers of the same identification problem. A cache is useful for repeated high-level lookups across many devices, while a probe is appropriate when a caller needs explicit scope, filters, or detailed partition and topology data.

```mermaid
sequenceDiagram
    participant Consumer as Consumer
    participant Cache as Cache API
    participant Probe as Probe API
    participant Device as Block Device

    Consumer->>Cache: Load or create cache
    Cache->>Device: Discover device metadata
    Device-->>Cache: Device and tag records
    Consumer->>Cache: Resolve device or tag
    Cache-->>Consumer: Device identity
    Consumer->>Probe: Create and configure probe
    Probe->>Device: Inspect superblocks, partitions, or topology
    Device-->>Probe: NAME=value and structural results
    Probe-->>Consumer: Structured metadata
    Consumer->>Probe: Free probe
    Consumer->>Cache: Release cache
```

## Error And Lifetime Considerations

The declarations return integer status values for most operations and null handles or null pointers for failed lookups and allocations. Consumers should check each construction, lookup, and probe step before using the returned handle or data.

Important lifetime rules include:

- Release caches with `blkid_put_cache` and probes with `blkid_free_probe`.
- End device and tag iterators with their matching iterator-end functions.
- Treat partition, partition-table, topology, and value results as associated with the owning probe or list; do not retain them after that owner is released or reset.
- Check lengths returned by value and string operations before copying data into caller-owned buffers.
- Respect `__ul_attribute__((nonnull))` contracts and do not pass null pointers to marked parameters.
- Respect `warn_unused_result` annotations on functions such as probe creation, device-name lookup, and tag evaluation.

`blkid_do_wipe` accepts a `dryrun` parameter. Calls that request an actual wipe can modify device metadata and should be isolated from normal read-only inventory paths.

## Compatibility And Deprecated API

The header exports C linkage when included from C++, allowing the same interface to be consumed by both languages. It also provides compiler-conditional `__ul_attribute__` support so diagnostics such as nonnull, deprecation, and unused-result can be enabled when supported by the compiler.

Deprecated request and filter names remain available unless `BLKID_DISABLE_DEPRECATED` is defined. The deprecated names map to newer superblock flags and probe-filter functions, including:

- `BLKID_PROBREQ_LABEL`, `BLKID_PROBREQ_UUID`, and related request macros.
- `blkid_probe_set_request`.
- `blkid_probe_filter_usage` and `blkid_probe_filter_types`.
- `blkid_probe_invert_filter` and `blkid_probe_reset_filter`.

New code should use the explicit superblock and partition APIs instead of these compatibility declarations.

## Operational Summary

The Util Linux Blkid X86 64 module is a generated platform-specific declaration layer rather than an independent service. Its runtime behavior comes from the linked util-linux `libblkid` implementation. The module supports a complete read-oriented storage-identification path:

1. Discover devices through a cache or construct a targeted probe.
2. Resolve device names, tags, UUIDs, or labels when using the high-level API.
3. Configure superblock, partition, and topology capabilities on a low-level probe.
4. Execute the probe and consume `NAME=value` or structured partition and topology results.
5. Release iterators, probes, lists, and caches according to their ownership boundaries.

This separation lets x86 64 osquery components reuse the same device-identification primitives for filesystem inventory, partition inspection, device resolution, and storage-geometry reporting without duplicating libblkid parsing logic.
