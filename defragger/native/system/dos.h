// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef INFILTRATR_DOS_H
#define INFILTRATR_DOS_H
#include "filesystem.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct IfsDosVolume IfsDosVolume;
typedef struct IfsDosFile IfsDosFile;
typedef struct {
    IfsHandler handler;
    uint32_t variant;
    int validation_status;
    int read_only;
} IfsDosDiskInfo;
/* Return the discovery status. On success the caller must examine
 * validation_status separately. This call only accepts a read-only host. */
int ifs_dos_inspect(const IfsFilesystem *, const IfsFsHostRuntimeV2 *, IfsDosDiskInfo *);
/* The host owns the runtime context, options and lease until unmount.
 * The caller serialises operations on the same volume. */
int ifs_dos_mount(IfsFilesystem *, const IfsFsHostRuntimeV2 *, IfsDosVolume **);
/* A registered extension such as allocation mapping must operate on the
 * exact session DOS validated and mounted. The caller serialises access and
 * may pass the borrowed handle only to this same provider until DOS unmounts. */
int ifs_dos_mount_handler(IfsFilesystem *registry, const IfsFsHostRuntimeV2 *host,
                          const IfsFsModuleApiV2 *provider, IfsDosVolume **out,
                          void **session);
const IfsHandler *ifs_dos_handler(const IfsDosVolume *);
const IfsFsVolumeInfoV2 *ifs_dos_info(const IfsDosVolume *);
int ifs_dos_stat(IfsDosVolume *, const char *path, IfsFsEntryV2 *);
int ifs_dos_entry(IfsDosVolume *, const char *path, uint32_t index, IfsFsEntryV2 *);
int ifs_dos_open(IfsDosVolume *, const char *path, uint32_t flags, IfsDosFile **);
int ifs_dos_read(IfsDosFile *, uint64_t offset, void *data, uint32_t capacity, uint32_t *bytes);
int ifs_dos_write(IfsDosFile *, uint64_t offset, const void *data, uint32_t length, uint32_t *bytes);
int ifs_dos_sync(IfsDosFile *);
int ifs_dos_close(IfsDosFile **);
int ifs_dos_unmount(IfsDosVolume **);
#ifdef __cplusplus
}
#endif
#endif
