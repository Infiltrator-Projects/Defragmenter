// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef INFILTRATR_FILESYSRES_H
#define INFILTRATR_FILESYSRES_H
#include "filesystem.h"
#ifdef __cplusplus
extern "C" {
#endif

#define IFS_FILESYSTEM_RESOURCE "FileSystem.resource"
/* Storage-only adapter for the Exec spelling. An unknown name or an
 * unavailable registry returns NULL. Release each successful snapshot
 * with ifs_filesystem_release(). Use ifs_filesystem_open() for diagnostics. */
IfsFilesystem *OpenResource(const char *name);

#ifdef __cplusplus
}
#endif
#endif
