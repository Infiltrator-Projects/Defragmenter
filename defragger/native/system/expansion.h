// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef INFILTRATR_EXPANSION_H
#define INFILTRATR_EXPANSION_H
#include <infiltratr/filesystem_module_v2.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct IfsExpansion IfsExpansion;
typedef struct IfsMedium IfsMedium;
typedef struct {
    char name[128], parent[128];
    uint32_t major_number, minor_number, partition, logical_sector, physical_sector;
    uint64_t start_bytes, size_bytes, disk_sequence; /* zero if unavailable */
    int read_only;
} IfsDevice;

/* Immutable snapshot of Linux block devices, including unformatted partitions.
 * Returned records are borrowed until the snapshot is released. */
int ifs_expansion_scan(IfsExpansion **out);
size_t ifs_expansion_count(const IfsExpansion *inventory);
const IfsDevice *ifs_expansion_get(const IfsExpansion *inventory, size_t index);
/* NULL starts at the first device. Pass the last borrowed result to
 * continue in this snapshot. -1 matches any Linux major or minor number. */
const IfsDevice *FindConfigDev(const IfsExpansion *inventory, const IfsDevice *previous,
                              int64_t major_number, int64_t minor_number);
void ifs_expansion_free(IfsExpansion *inventory);
/* Neither opener grants write access. A partition device is already relative
 * to its start. Do not add start_bytes to any request on its runtime. */
int ifs_expansion_open(const IfsExpansion *inventory, size_t index, IfsMedium **out);
int ifs_expansion_image(const char *path, uint32_t sector, IfsMedium **out);
const IfsFsHostRuntimeV2 *ifs_expansion_runtime(const IfsMedium *medium);
/* Failure is sticky. Rescan and open a fresh lease after a change. */
int ifs_expansion_check(IfsMedium *medium);
void ifs_expansion_close(IfsMedium *medium);
#ifdef __cplusplus
}
#endif
#endif
