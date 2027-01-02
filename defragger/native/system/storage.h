/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LD_STORAGE_LIBRARIES_H
#define LD_STORAGE_LIBRARIES_H
#include "library.h"
#include "filesysres.h"
#include "dos_calls.h"

/* Old, isolated provider tests build their own single-module tree. The
 * installed application never compiles the stand-alone fixture selector. */
#if defined(IFS_MODULE_TESTING) && !defined(IFS_REQUIRE_SYSTEM_LIBRARIES)
#define LD_LEGACY_FIXTURE 1
#endif
typedef struct {
    LdLibrary fs,dos;
    IfsFilesystem *registry;
    __typeof__(&OpenResource) OpenResource;
    __typeof__(&ifs_filesystem_from_directory) ifs_filesystem_from_directory;
    __typeof__(&ifs_filesystem_release) ifs_filesystem_release;
    __typeof__(&ifs_filesystem_count) ifs_filesystem_count;
    __typeof__(&ifs_filesystem_get) ifs_filesystem_get;
    __typeof__(&ifs_filesystem_api) ifs_filesystem_api;
    __typeof__(&ifs_filesystem_identify) ifs_filesystem_identify;
    __typeof__(&ifs_dos_mount_handler) ifs_dos_mount_handler;
    __typeof__(&ifs_dos_unmount) ifs_dos_unmount;
    __typeof__(&Info) Info;
    __typeof__(&ExNext) ExNext;
} LdStorage;
static void ld_storage_close(LdStorage *s)
{
    if(s->registry)s->ifs_filesystem_release(s->registry);
    s->registry=NULL;
    ld_library_close(&s->dos);
    ld_library_close(&s->fs);
}
static int ld_storage_open(LdStorage *s,int need_dos)
{
    memset(s,0,sizeof *s);
    int dir=ld_library_directory(0);
    int status=IFS_REGISTRY_INCOMPLETE;
    if(dir<0)return status;
    if(ld_library_open(&s->fs,dir,IFS_FILESYSTEM_RESOURCE)){
#ifdef LD_LEGACY_FIXTURE
        struct stat st;
        if(fstatat(dir,IFS_FILESYSTEM_RESOURCE,&st,AT_SYMLINK_NOFOLLOW)<0 && errno==ENOENT){
            close(dir);
            return 0;
        }
#endif
        fputs(IFS_FILESYSTEM_RESOURCE " missing or unusable. Cannot select a filesystem.\n",stderr);
        goto done;
    }
#define FS_LOAD(name) LD_LIBRARY_SYMBOL(s->fs,s,name)
    if(FS_LOAD(OpenResource) || FS_LOAD(ifs_filesystem_from_directory) || FS_LOAD(ifs_filesystem_release) ||
       FS_LOAD(ifs_filesystem_count) || FS_LOAD(ifs_filesystem_get) ||
       FS_LOAD(ifs_filesystem_api) || FS_LOAD(ifs_filesystem_identify)){
        fputs(IFS_FILESYSTEM_RESOURCE " does not provide the required registry interface.\n",stderr);
        goto done;
    }
#undef FS_LOAD
    if(need_dos){
#define DOS_LOAD(name) LD_LIBRARY_SYMBOL(s->dos,s,name)
        if(ld_library_open(&s->dos,dir,"DOS.so") || DOS_LOAD(ifs_dos_mount_handler) ||
           DOS_LOAD(ifs_dos_unmount) || DOS_LOAD(Info) || DOS_LOAD(ExNext)){
            fputs("DOS.so 0.4.0 or later is required for file operations.\n",stderr);
            goto done;
        }
#undef DOS_LOAD
    }
#ifdef IFS_MODULE_TESTING
    int drivers=openat(dir,"Filesystems",O_RDONLY|O_NOFOLLOW|O_DIRECTORY|O_CLOEXEC);
    if(drivers<0){status=IFS_REGISTRY_UNAVAILABLE;goto done;}
    status=s->ifs_filesystem_from_directory(drivers,&s->registry);
    close(drivers);
#else
    s->registry=s->OpenResource(IFS_FILESYSTEM_RESOURCE);
    status=s->registry ? IFS_FS_OK : IFS_REGISTRY_INCOMPLETE;
#endif
    if(!status && !s->registry)status=IFS_REGISTRY_INCOMPLETE;
done:
    close(dir);
    if(status)ld_storage_close(s);
    return status;
}
static const IfsFsModuleApiV2 *ld_storage_provider(const LdStorage *s,const char *id,const char *file)
{
    for(size_t i=0;i<s->ifs_filesystem_count(s->registry);++i){
        const IfsHandler *e=s->ifs_filesystem_get(s->registry,i);
        if(e && !strcmp(e->format,id) && (!file || !strcmp(e->filename,file)))
            return s->ifs_filesystem_api(s->registry,i);
    }
    return NULL;
}
#endif
