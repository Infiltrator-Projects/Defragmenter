// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef INFILTRATR_FILESYSRES_H
#define INFILTRATR_FILESYSRES_H
#include "filesystem.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Pass the installed library filename to OpenResource(). */
#define IFS_FILESYSTEM_RESOURCE "Filesystem.so"
/* An unknown name or an unavailable registry returns NULL.
 * Release the snapshot with ifs_filesystem_release().
 * Use ifs_filesystem_open() for diagnostics. */
IfsFilesystem *OpenResource(const char *name);

#ifdef __cplusplus
}
#endif
#endif
