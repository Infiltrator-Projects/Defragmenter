// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef INFILTRATR_DOS_NODE_H
#define INFILTRATR_DOS_NODE_H
#include <infiltratr/filesystem_module_v2.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Shared value contract. No module pointers, host leases or process handles. */
enum { DLT_DEVICE=0, DLT_VOLUME=2, DLT_NONBINDING=4 };
enum { IFS_DOS_REGISTERED=0, IFS_DOS_KERNEL=1, IFS_DOS_PUBLISHED=2 };
typedef struct {
    uint64_t disk_sequence, mount_id, endpoint[2];
    uint32_t type, source, major_number, minor_number, boot_candidate;
    int32_t boot_priority;
    char name[256], device[256], handler[64], target[4097];
} IfsDosEntry;

/* A borrowed registration port for Expansion. Valid under a DOS write lock. */
typedef struct {
    size_t entry_bytes;
    void *context;
    int (*add)(void *context, const IfsDosEntry *node);
} IfsDosNodePort;

#ifdef __cplusplus
}
#endif
#endif
