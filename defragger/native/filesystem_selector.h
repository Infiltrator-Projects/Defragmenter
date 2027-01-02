// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef INFILTRATR_FILESYSTEM_SELECTOR_H
#define INFILTRATR_FILESYSTEM_SELECTOR_H
#include <infiltratr/filesystem_module_v2.h>
#ifdef __cplusplus
extern "C" {
#endif
#define IFS_REGISTRY_AMBIGUOUS (-20)
#define IFS_REGISTRY_UNAVAILABLE (-21)
#define IFS_REGISTRY_INCOMPLETE (-22)
/* Narrow, value-only interface for hosts that manage their own target
 * leases and load their own operation providers after discovery. */
typedef int (*IfsSelectFilesystemV2)(int, const IfsFsHostRuntimeV2 *,
                                     const char *const *, size_t,
                                     char *, size_t, char *, size_t);
int ifs_filesystem_select_v2(int dir, const IfsFsHostRuntimeV2 *host,
                             const char *const *formats, size_t count,
                             char *id, size_t id_capacity,
                             char *filename, size_t filename_capacity);
#ifdef __cplusplus
}
#endif
#endif
