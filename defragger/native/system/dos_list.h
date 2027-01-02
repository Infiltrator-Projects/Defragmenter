// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef INFILTRATR_DOS_LIST_H
#define INFILTRATR_DOS_LIST_H
#include "dos.h"
#include "dos_node.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { LDF_READ=1, LDF_WRITE=2, LDF_DEVICES=4, LDF_VOLUMES=8, LDF_ASSIGNS=16,
       LDF_ALL=LDF_DEVICES|LDF_VOLUMES|LDF_ASSIGNS };
typedef struct IfsDosList IfsDosList;
/* Select one access mode and one or more classes. All lists in the same
 * runtime directory and mount namespace use a common reader/writer lock.
 * Do not nest locks. Borrowed entries expire on removal or unlock. */
int LockDosList(unsigned flags, IfsDosList **out);
int AttemptLockDosList(unsigned flags, IfsDosList **out);
int UnLockDosList(IfsDosList **list);
const IfsDosEntry *NextDosEntry(const IfsDosList *list, const IfsDosEntry *previous, unsigned classes);
const IfsDosEntry *FindDosEntry(const IfsDosList *list, const IfsDosEntry *previous,
                               const char *name, unsigned classes);
IfsDosEntry *MakeDosEntry(const char *name, uint32_t type);
void FreeDosEntry(IfsDosEntry *entry);
/* Add copies the record. Rem takes a borrowed record from this lock.
 * Use AssignPath for assignments. A NULL target removes the assignment. */
int AddDosEntry(IfsDosList *list, const IfsDosEntry *entry);
int RemDosEntry(IfsDosList *list, const IfsDosEntry *entry);
int AssignPath(IfsDosList *list, const char *name, const char *target);
const IfsDosNodePort *ifs_dos_node_port(IfsDosList *list);

/* Resolve a native absolute path or a registered name followed by /path.
 * The returned copy survives unlock. path is relative to the volume root
 * with a leading slash. An offline device returns IFS_FS_NOT_FOUND. */
typedef struct { IfsDosEntry entry; char path[4097]; } IfsDevProc;
int GetDeviceProc(const char *path, IfsDevProc **out);
void FreeDeviceProc(IfsDevProc *proc);
/* DeviceProc returns the endpoint record for a published user-space handler.
 * IsFileSystem tests the resolved handler, never an on-disk signature. */
int DeviceProc(const char *path, IfsDosEntry *out);
int IsFileSystem(const char *name, int *result);

/* Optional read-only handler port for a validated, explicitly published
 * volume. The owner pumps one request per serve call on its volume thread.
 * Publish, unpublish and resolve outside any list lock. */
typedef struct IfsDosPort IfsDosPort;
int ifs_dos_publish(IfsDosVolume *volume, const char *name, const char *device, IfsDosPort **out);
int ifs_dos_serve(IfsDosPort *port, int timeout_ms);
int ifs_dos_unpublish(IfsDosPort **port);
int ifs_dos_read_named(const IfsDevProc *proc, uint64_t offset, void *data,
                       uint32_t length, uint32_t *bytes);
#define IFS_DOS_MESSAGE_BYTES 65536u

#ifdef __cplusplus
}
#endif
#endif
