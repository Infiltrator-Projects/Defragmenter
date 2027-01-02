// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef INFILTRATR_FILESYSTEM_REGISTRY_H
#define INFILTRATR_FILESYSTEM_REGISTRY_H
#include "../filesystem_selector.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct IfsFilesystem IfsFilesystem;
typedef struct {
    char format[IFS_FS_MAX_FORMAT_ID + 1u], filename[64];
    uint64_t groups;
    int separate_identity;
} IfsHandler;

/* An immutable registry holds the descriptors and their open images.
 * All borrowed pointers expire on the final release. */
int ifs_filesystem_open(IfsFilesystem **out);
int ifs_filesystem_from_directory(int directory_fd, IfsFilesystem **out);
IfsFilesystem *ifs_filesystem_retain(IfsFilesystem *registry);
void ifs_filesystem_release(IfsFilesystem *registry);
size_t ifs_filesystem_count(const IfsFilesystem *registry);
const IfsHandler *ifs_filesystem_get(const IfsFilesystem *registry, size_t index);
/* Pass NULL,0 for all handlers or restrict the search to exact format IDs.
 * Only IFS_FS_OK produces an index. A caller must still validate the target. */
int ifs_filesystem_identify(const IfsFilesystem *registry, const IfsFsHostRuntimeV2 *host,
                            const char *const *formats, size_t count, size_t *index);
/* Re-run strict CORE.probe on the target owned by the caller. */
int ifs_filesystem_validate(const IfsFilesystem *registry, size_t index,
                            const IfsFsHostRuntimeV2 *host, uint32_t *variant);
const IfsFsModuleApiV2 *ifs_filesystem_api(const IfsFilesystem *registry, size_t index);
#ifdef __cplusplus
}
#endif
#endif
