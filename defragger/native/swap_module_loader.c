/* SPDX-License-Identifier: GPL-3.0-or-later
 * SWAP operations are dispatched through the sole Common V2 ABI.
 * Defragmenter owns trusted module discovery and the exclusive target lease;
 * Each SWAP provider owns all swap metadata and geometry interpretation.
 * A V2 CORE-only provider must never be mistaken for a qualified DEFRAG
 * writer: the generic host rejects unsupported requests before writing.
 */
#include "common_v2_worker.h"
#include "infiltratr/filesystem_module_v2.h"
#include <stdio.h>
#include <string.h>

static int identify_swap(const IfsDefragHostV2 *host,
                         void *symbol, void *opaque)
{
    IfsFsModuleApiEntryV2 entry = NULL;
    const IfsFsModuleApiV2 *api;
    const IfsFsCoreOpsV2 *core;
    const IfsFsVolumeOpsV2 *volume;
    (void)host;
    const char *id = opaque;
    _Static_assert(sizeof(entry) == sizeof(symbol),
                   "dynamic symbol pointer width");
    memcpy(&entry, &symbol, sizeof(entry));
    api = entry ? entry() : NULL;
    if (!ifs_fs_api_v2_valid(api, id) ||
        !(api->runtime_profiles & IFS_FS_PROFILE_HOSTED))
        return 1;
    core = (const IfsFsCoreOpsV2 *)ifs_fs_group_v2(
        api, IFS_FS_GROUP_CORE);
    volume = (const IfsFsVolumeOpsV2 *)ifs_fs_group_v2(
        api, IFS_FS_GROUP_VOLUME);
    if (!core || !core->probe ||
        !(core->header.capabilities & IFS_FS_CORE_PROBE) ||
        !volume || !volume->format ||
        !(volume->header.capabilities & IFS_FS_VOLUME_FORMAT))
        return 1;
    printf("defragmenter-swap-worker: strict Common V2 %s verified\n", id);
    return 0;
}

int main(int argc, char **argv)
{
    static const char *const formats[] = {"swap0", "swap"};
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        unsigned found = 0;
        for (size_t i = 0; i < sizeof(formats) / sizeof(formats[0]); ++i) {
            char filename[64] = {0};
            if (ifs_filesystem_module_find_readonly_v2(formats[i],filename,sizeof(filename)))
                continue;
            char id[16];
            snprintf(id,sizeof(id),"%s",formats[i]);
            if (ifs_filesystem_module_call(id,filename,IFS_FS_COMMON_EXPORT_V2,identify_swap,id))
                return 1;
            ++found;
        }
        return found ? 0 : 1;
    }
    /* Require an unambiguous signature before the capability check. */
    return ifs_v2_worker_dispatch(argc,argv,formats,sizeof(formats)/sizeof(formats[0]));
}
