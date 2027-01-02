// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef INFILTRATR_DOS_CALLS_H
#define INFILTRATR_DOS_CALLS_H
#include "dos.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Classic names with native Infiltrator data types and Common V2 status
 * returns. The short names are opt-in for applications sharing a namespace.
 * Paths are absolute within one mounted volume. Serialise calls per volume. */
int Open(IfsDosVolume *volume, const char *path, uint32_t flags, IfsDosFile **out);
int Close(IfsDosFile **file);
/* The cursor starts at zero. Only successful transfers advance it.
 * The older positional ifs_dos_read/write calls leave this cursor alone. */
int Read(IfsDosFile *file, void *data, uint32_t capacity, uint32_t *bytes);
int Write(IfsDosFile *file, const void *data, uint32_t length, uint32_t *bytes);
enum { IFS_DOS_OFFSET_BEGINNING = -1, IFS_DOS_OFFSET_CURRENT = 0, IFS_DOS_OFFSET_END = 1 };
/* Requires a regular file with a stable path and provider stat support.
 * On success stores the old position. Rejects seeks past EOF. */
int Seek(IfsDosFile *file, int64_t displacement, int origin, uint64_t *previous);
/* No input buffering. Writers use the provider's durable sync operation. */
int Flush(IfsDosFile *file);
/* Borrowed mount information, valid until unmount. */
const IfsFsVolumeInfoV2 *Info(const IfsDosVolume *volume);
int Examine(IfsDosVolume *volume, const char *path, IfsFsEntryV2 *entry);
/* Start next at zero for each directory. It advances on success only. */
int ExNext(IfsDosVolume *volume, const char *path, uint64_t *next, IfsFsEntryV2 *entry);

#ifdef __cplusplus
}
#endif
#endif
