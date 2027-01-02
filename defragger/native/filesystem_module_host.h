/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DEFRAGMENTER_FILESYSTEM_MODULE_HOST_H
#define DEFRAGMENTER_FILESYSTEM_MODULE_HOST_H
#include "filesystem_defrag_abi.h"
#include "infiltratr/filesystem_media_v2.h"
typedef int (*IfsFilesystemCall)(const IfsDefragHostV2 *, void *, void *);
/* A non-Defrag callback must validate its requested ABI, complete structure,
 * format identity and required methods before opening a writable target. */
int ifs_filesystem_module_call(const char *, const char *, const char *,
                               IfsFilesystemCall, void *);
/* Bind Common V2 to an already-open native target. Keep the binding and
 * target alive until the provider finishes using the runtime. */
typedef struct {
    const IfsDefragHostV2 *services;
    IfsDefragTarget target;
} IfsFilesystemTargetV2;
int ifs_filesystem_target_runtime_v2(IfsFilesystemTargetV2 *binding,
                                     int writable, uint32_t requested_sector,
                                     IfsFsHostRuntimeV2 *runtime);
int ifs_filesystem_module_run(const char *, const char *, int, char **);
/* Direct read-only Common V2 catalogue. On success *json belongs to the
 * caller (free); no executable override or subprocess participates. */
int ifs_filesystem_module_capture_map_v2(const char *format,const char *target,
                                         char **json,size_t maximum_bytes);
/* Inventory trusted hosted Common V2 modules including those without DEFRAG. */
int ifs_filesystem_module_list_v2(void);
/* Resolve a trusted installed SO by its exported format_id, not filename. */
int ifs_filesystem_module_find_v2(const char *, char *, size_t);
/* Obtain the actual DEFRAG capability mask of the unique provider. */
int ifs_filesystem_module_capabilities_v2(const char *,uint64_t *);
int ifs_filesystem_module_operations_v2(const char *,uint64_t *defrag,uint64_t *media);
/* CORE + VOLUME readers are discoverable before DEFRAG is qualified. */
int ifs_filesystem_module_find_readonly_v2(const char *, char *, size_t);
/* Enumerate trusted installed providers; callback strings are borrowed. */
typedef int (*IfsFilesystemVisitorV2)(void *,const char *,uint64_t,uint64_t,uint64_t);
int ifs_filesystem_module_visit_v2(IfsFilesystemVisitorV2,void *);
/* A positive identity is a routing result only. All operations revalidate
 * through the strict CORE probe on their own bound target before use. */
enum {
    IFS_DETECT_FAILED = -1, IFS_DETECT_AMBIGUOUS = -2,
    IFS_DETECT_ABSENT = -3, IFS_DETECT_INCOMPLETE = -4,
    IFS_DETECT_UNAVAILABLE = -5
};
const char *ifs_detection_reason(int status);
const char *ifs_validation_reason(int status);
int ifs_filesystem_module_validate_v2(const char *format, const char *filename,
                                      const char *target, int *status);
/* Discover one format using the identity extension of installed CORE tables. */
int ifs_filesystem_module_detect_installed_v2(const char *,char *,size_t,char *,size_t);
/* Resolve exactly one format from a list using the same provider identity callbacks. */
int ifs_filesystem_module_detect_v2(const char *,const char *const *,size_t,char *,size_t,char *,size_t);
int ifs_filesystem_journal_matches(const char *, const char *);
#endif
