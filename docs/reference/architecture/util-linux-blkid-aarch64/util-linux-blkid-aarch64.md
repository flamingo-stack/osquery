# Util Linux Blkid Aarch64

The Util Linux Blkid Aarch64 module is the AArch64 public interface for `libblkid`, the util-linux library used to identify block devices, inspect filesystem metadata, resolve device references, and enumerate partition structures. In this repository, the module is represented by the generated header `libraries/cmake/source/util-linux/generated/aarch64/include/blkid/blkid.h`.

The header exposes opaque handles and function declarations rather than implementation bodies. Consumers use those handles to choose either the high-level cache API or the low-level probe API. The interface is compiled for the AArch64 target and reports libblkid version `2.35.2`, dated `20-May-2020`.

## Module Scope

The module provides five closely related capabilities:

- **Device and cache management:** Maintain a cache of known devices, probe devices into that cache, and iterate over cached entries.
- **Metadata resolution:** Read filesystem tags, resolve tags or specifications to device names, and encode safe values.
- **Low-Level Probing:** Inspect a device or file for filesystem, topology, partition, and generic `NAME=value` results.
- **Partition Inspection:** Enumerate partition tables and partitions, then read their identifiers, ranges, types, and flags.
- **Architecture-Specific ABI Exposure:** Provide the AArch64 declarations and opaque handle types consumed by native targets.

The module does not define a query table, command-line interface, persistence policy, or device-monitoring loop. Those concerns belong to callers that link against the library.

## Architecture Overview

The public API is organized around a cache-oriented path and a probe-oriented path. Both paths ultimately operate on block-device metadata, but they expose different levels of control.

```mermaid
flowchart TD
    Caller["AArch64 Consumer"] --> Header["Generated blkid.h Interface"]
    Header --> CacheApi["Cache And Device API"]
    Header --> ProbeApi["Low-Level Probe API"]
    CacheApi --> Metadata["Device Metadata"]
    ProbeApi --> Superblocks["Superblock Results"]
    ProbeApi --> Topology["Topology Results"]
    ProbeApi --> Partitions["Partition Results"]
    Metadata --> Caller
    Superblocks --> Caller
    Topology --> Caller
    Partitions --> Caller
```

### Interface Boundaries

The header uses forward-declared structures and typedefs to hide internal representations:

| Handle | Represents | Typical Use |
| --- | --- | --- |
| `blkid_cache` | Information about system devices | High-level lookup, probing, and cache lifecycle |
| `blkid_dev` | One device entry | Read a device name or inspect tags |
| `blkid_probe` | Low-level probing state | Configure and execute detailed device inspection |
| `blkid_topology` | Device topology information | Read sector sizes, alignment, and I/O characteristics |
| `blkid_partlist` | Detected partitions and partition tables | Enumerate partition structures |
| `blkid_partition` | One partition | Read partition identity, position, type, and flags |
| `blkid_parttable` | One partition table | Read table type, identifier, and offset |
| `blkid_tag_iterate` | Tag iterator for a device | Iterate `NAME=value` metadata |
| `blkid_dev_iterate` | Device iterator for a cache | Iterate matching cached devices |

Because these are opaque pointers, callers should use the declared lifecycle and accessor functions rather than allocating or modifying the structures directly.

## Data And Control Flow

The normal low-level flow is to create a probe, attach it to a file descriptor or filename, enable the desired probing domains, execute a probe operation, read results, and release the probe.

```mermaid
sequenceDiagram
    participant Consumer
    participant Probe as "blkid Probe"
    participant Device as "Block Device"
    Consumer->>Probe: Create probe
    Consumer->>Probe: Set device or filename
    Consumer->>Probe: Configure superblocks, topology, or partitions
    Probe->>Device: Read device metadata
    Device-->>Probe: Return signatures and structures
    Consumer->>Probe: Execute probe operation
    Probe-->>Consumer: Return status and NAME=value results
    Consumer->>Probe: Read values or partition objects
    Consumer->>Probe: Free probe
```

The high-level cache flow is different: the caller obtains or creates a cache, probes all or selected devices, looks up a device, and optionally iterates tags or devices.

```mermaid
flowchart LR
    Start["Create Or Load Cache"] --> Scan["Probe All, New, Or Removable Devices"]
    Scan --> Lookup["Get Device Or Find By Tag"]
    Lookup --> Tags["Iterate Tags Or Read Tag Value"]
    Tags --> Release["Release Cache"]
    Lookup --> Resolve["Resolve Tag Or Specification"]
    Resolve --> Release
```

## Cache And Device API

### Cache Lifecycle

The cache functions define the high-level ownership boundary:

- `blkid_get_cache` obtains a cache, optionally using a cache filename.
- `blkid_probe_all` probes all available devices.
- `blkid_probe_all_new` probes devices not already represented by the cache.
- `blkid_probe_all_removable` limits probing to removable devices.
- `blkid_gc_cache` performs cache garbage collection.
- `blkid_put_cache` releases the cache.

The caller should retain the cache while performing lookups and release it when the high-level operation is complete.

### Device Lookup And Iteration

`blkid_get_dev` retrieves a `blkid_dev` for a device name. Its flags define lookup behavior:

| Flag | Meaning |
| --- | --- |
| `BLKID_DEV_FIND` | Look up an existing entry and return no entry when absent |
| `BLKID_DEV_CREATE` | Create an empty device structure when absent |
| `BLKID_DEV_VERIFY` | Verify that the cached structure matches the device |
| `BLKID_DEV_NORMAL` | Combine creation and verification for normal access |

A `blkid_dev_iterate` handle supports filtered enumeration. Callers begin iteration with `blkid_dev_iterate_begin`, configure an optional search type and value using `blkid_dev_set_search`, retrieve entries with `blkid_dev_next`, and finish with `blkid_dev_iterate_end`.

`blkid_dev_devname` returns the device name associated with a device handle. The declaration marks the result as `warn_unused_result`, so callers are expected to handle the returned value.

## Metadata Resolution And Tags

The high-level API treats device metadata as tags. Common operations include:

- `blkid_get_tag_value` retrieves one tag value for a named device.
- `blkid_get_devname` finds a device using a token and value.
- `blkid_find_dev_with_tag` finds a cached device with a matching tag.
- `blkid_tag_iterate_begin`, `blkid_tag_next`, and `blkid_tag_iterate_end` enumerate tags on a device.
- `blkid_dev_has_tag` checks whether a device has a particular tag.
- `blkid_parse_tag_string` splits a tag expression into type and value.
- `blkid_evaluate_tag` resolves a tag expression to a device name.
- `blkid_evaluate_spec` resolves a device specification to a device name.

The evaluation functions can accept a cache pointer so resolution can reuse or populate cache state. Returned strings are owned according to the underlying libblkid contract; callers should follow the library's allocation and release expectations when integrating them.

The encoding helpers provide safe output handling:

- `blkid_encode_string` encodes a string into a destination buffer.
- `blkid_safe_string` produces a safe representation in a destination buffer.

## Low-Level Probe API

A `blkid_probe` is the central object for detailed inspection. It can be created with `blkid_new_probe` or initialized from a filename with `blkid_new_probe_from_filename`. `blkid_free_probe` releases it, while `blkid_reset_probe` resets its state for reuse.

### Device Configuration

The probe can be attached to a file descriptor with `blkid_probe_set_device`. Its configured range is described through:

- `blkid_probe_get_fd`
- `blkid_probe_get_size`
- `blkid_probe_get_offset`
- `blkid_probe_get_sectors`
- `blkid_probe_get_sectorsize`
- `blkid_probe_set_sectorsize`
- `blkid_probe_get_devno`
- `blkid_probe_get_wholedisk_devno`
- `blkid_probe_is_wholedisk`

`blkid_probe_reset_buffers` clears probe buffers, and `blkid_probe_hide_range` excludes a byte range from consideration. These controls are useful when the caller must constrain what part of a device is examined.

### Probe Domains

The probe can independently enable or configure three domains:

1. **Superblocks:** Identify filesystem and other known signatures.
2. **Topology:** Read logical and physical device geometry.
3. **Partitions:** Identify partition tables and entries.

```mermaid
flowchart TD
    Probe["Configured Probe"] --> Super["Superblock Detection"]
    Probe --> Topo["Topology Detection"]
    Probe --> Parts["Partition Detection"]
    Super --> Values["NAME=value Results"]
    Topo --> Geometry["Sector And Alignment Data"]
    Parts --> Table["Partition Table And Entries"]
```

## Superblock Probing

Superblock probing can be enabled with `blkid_probe_enable_superblocks`. The API supports filters by filesystem type and usage, plus flags controlling which values are returned.

### Result Flags

The default request is `BLKID_SUBLKS_DEFAULT`, which combines label, UUID, filesystem type, and secondary type results. Additional flags include:

- `BLKID_SUBLKS_LABEL` and `BLKID_SUBLKS_LABELRAW`
- `BLKID_SUBLKS_UUID` and `BLKID_SUBLKS_UUIDRAW`
- `BLKID_SUBLKS_TYPE`
- `BLKID_SUBLKS_SECTYPE`
- `BLKID_SUBLKS_USAGE`
- `BLKID_SUBLKS_VERSION`
- `BLKID_SUBLKS_MAGIC`
- `BLKID_SUBLKS_BADCSUM`

`blkid_probe_set_superblocks_flags` selects these behaviors. `blkid_probe_reset_superblocks_filter` resets the filter, while `blkid_probe_invert_superblocks_filter` inverts it.

### Superblock Filters

`blkid_probe_filter_superblocks_type` accepts `BLKID_FLTR_NOTIN` or `BLKID_FLTR_ONLYIN` and a list of filesystem names. `blkid_probe_filter_superblocks_usage` applies the same inclusion model to usage categories:

- `BLKID_USAGE_FILESYSTEM`
- `BLKID_USAGE_RAID`
- `BLKID_USAGE_CRYPTO`
- `BLKID_USAGE_OTHER`

`blkid_known_fstype` checks whether a filesystem type is recognized, and `blkid_superblocks_get_name` enumerates supported superblock names and their usage values.

## Topology Probing

Topology probing is enabled with `blkid_probe_enable_topology`. Once enabled, `blkid_probe_get_topology` returns a topology handle. The following accessors expose geometry used to understand device layout and I/O behavior:

- `blkid_topology_get_alignment_offset`
- `blkid_topology_get_minimum_io_size`
- `blkid_topology_get_optimal_io_size`
- `blkid_topology_get_logical_sector_size`
- `blkid_topology_get_physical_sector_size`

These values describe the device rather than filesystem contents. They can help callers reason about alignment and efficient I/O without interpreting partition metadata themselves.

## Partition Probing

Partition probing is enabled with `blkid_probe_enable_partitions`. The filter can be reset or inverted, and `blkid_probe_filter_partitions_type` can limit recognized partition table types.

Partition probing flags include:

- `BLKID_PARTS_FORCE_GPT`, which requests GPT-oriented handling.
- `BLKID_PARTS_ENTRY_DETAILS`, which requests additional entry details.
- `BLKID_PARTS_MAGIC`, which includes partition-table magic information.

`blkid_probe_set_partitions_flags` applies these options. `blkid_probe_get_partitions` returns a `blkid_partlist` that can be inspected with the list and table accessors.

### Partition Collections

A partition list supports the following operations:

- `blkid_partlist_numof_partitions` returns the number of detected entries.
- `blkid_partlist_get_table` returns the associated partition table.
- `blkid_partlist_get_partition` gets an entry by list position.
- `blkid_partlist_get_partition_by_partno` gets an entry by partition number.
- `blkid_partlist_devno_to_partition` maps a device number to an entry.

A `blkid_partition` exposes its name, UUID, partition number, start offset, size, type, type string, and flags. Boolean classification helpers identify logical, extended, and primary partitions.

A `blkid_parttable` exposes its type, identifier, offset, and parent partition. `blkid_known_pttype` tests whether a partition-table type is recognized, and `blkid_partitions_get_name` enumerates known partition-table names.

## Generic Probe Results

The generic low-level interface returns results as `NAME=value` pairs. The main operations are:

- `blkid_do_probe` performs a standard probe step.
- `blkid_do_safeprobe` performs a conservative probe.
- `blkid_do_fullprobe` performs a full probe.
- `blkid_probe_numof_values` reports the number of returned values.
- `blkid_probe_get_value` reads a value by index.
- `blkid_probe_lookup_value` reads a value by name.
- `blkid_probe_has_value` checks whether a named value exists.
- `blkid_probe_step_back` moves the probe back one step.

The value accessors return a name, data pointer, and length where applicable. Consumers should use the reported length when handling data that may not be a conventional null-terminated string.

`blkid_do_wipe` is also exposed and accepts a dry-run flag. Because this operation can alter probe-visible metadata, callers should invoke it only with an explicit operational policy and appropriate permissions.

## Error And Ownership Considerations

The declarations use integer return values for status-bearing operations and null pointers for failed object creation or lookup. A consumer should therefore validate:

- Cache, probe, iterator, partition-list, and partition-table handles before dereferencing them.
- Integer return codes before consuming output parameters.
- Output pointers and lengths returned by value accessors.
- The lifetime of a cache or probe before using handles derived from it.
- The ownership requirements of strings returned by resolution functions.

Several declarations use `__ul_attribute__((nonnull))` and `__ul_attribute__((warn_unused_result))`. These annotations communicate expected calling conventions to supported compilers. The header also defines a compatibility implementation of `__ul_attribute__` when compiler support is unavailable.

## Compatibility Surface

The header retains deprecated names and functions unless `BLKID_DISABLE_DEPRECATED` is defined. Deprecated request macros map to the newer superblock flags, while deprecated filter functions map conceptually to the current filtering API.

New integrations should prefer the current APIs:

- Use `blkid_probe_set_superblocks_flags` instead of `blkid_probe_set_request`.
- Use `blkid_probe_filter_superblocks_usage` instead of `blkid_probe_filter_usage`.
- Use `blkid_probe_filter_superblocks_type` instead of `blkid_probe_filter_types`.
- Use the explicit reset and invert functions for superblock filters instead of the legacy generic filter functions.

## AArch64 Integration Role

The AArch64 qualifier identifies the generated target-specific header location and compilation surface. The logical API is the libblkid interface described above, while the generated path allows the build to select declarations associated with the AArch64 artifact.

This module is a library interface, not a standalone executable. Runtime behavior depends on the libblkid implementation linked into the consuming AArch64 binary, the accessibility of block devices, permissions, and the metadata present on those devices.

## Operational Summary

A consumer integrating this module can follow this sequence:

1. Select the high-level cache API for ordinary device and tag lookups, or the low-level probe API for controlled inspection.
2. Create the cache or probe and verify the returned handle.
3. Configure the desired search, superblock, topology, or partition filters.
4. Execute probing and check every status return value.
5. Read device names, tags, generic values, topology data, or partition structures.
6. Release iterators and owning cache or probe objects at the end of the operation.

The resulting separation between cache lookup and explicit probing lets callers balance convenience, control, and the amount of device metadata they need to collect.
