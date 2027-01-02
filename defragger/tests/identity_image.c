/* SPDX-License-Identifier: GPL-3.0-or-later
 * Build a fresh disposable regular image using one trusted test provider's
 * own format profile. Never accept an existing output, even a
 * symlink. All writes are confined to this freshly created descriptor. */
#define _POSIX_C_SOURCE 200809L
#include "../native/filesystem_identity_v2.h"
#include <infiltratr/filesystem_format_choices_v2.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <time.h>
#include <unistd.h>
typedef struct { int fd; uint64_t size; } Image;
static int fetch(void *p,uint64_t off,void *buf,uint32_t n) {
    Image *im=p;
    return off<=im->size && n<=im->size-off && pread(im->fd,buf,n,(off_t)off)==n ? 0 : -1;
}
static int fail_read(void *p,uint64_t off,void *buf,uint32_t n) {
    (void)p; (void)off; (void)buf; (void)n;
    return -1;
}
static int save(void *p,uint64_t off,const void *buf,uint32_t n) {
    Image *im=p;
    return off<=im->size && n<=im->size-off && pwrite(im->fd,buf,n,(off_t)off)==n ? 0 : -1;
}
static int sync_image(void *p) {return fsync(((Image *)p)->fd);}
static void *alloc_bytes(void *p,size_t n){(void)p;return malloc(n);}
static void free_bytes(void *p,void *buf){(void)p;free(buf);}
static uint64_t ns(clockid_t id) {
    struct timespec time;
    return clock_gettime(id,&time)?0:(uint64_t)time.tv_sec*1000000000u+time.tv_nsec;
}
static uint64_t mono(void *p){(void)p;return ns(CLOCK_MONOTONIC);}
static uint64_t real(void *p){(void)p;return ns(CLOCK_REALTIME);}
static int entropy(void *p,void *b,uint32_t n){(void)p;return getrandom(b,n,0)==n?0:-1;}
int main(int argc,char **argv) {
    if(argc!=3 && argc!=4)return 2;
    void *so=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);
    if(!so){fprintf(stderr,"%s\n",dlerror());return 2;}
    void *sym=dlsym(so,IFS_FS_COMMON_EXPORT_V2);
    IfsFsModuleApiEntryV2 entry;
    _Static_assert(sizeof(entry)==sizeof(sym),"entry width");
    memcpy(&entry,&sym,sizeof entry);
    const IfsFsModuleApiV2 *api=entry?entry():NULL;
    if(!api || !ifs_fs_api_v2_valid(api,api->format_id))return 3;
    const IfsFsCoreOpsV2 *core=(const void *)ifs_fs_group_v2(api,IFS_FS_GROUP_CORE);
    const IfsFsIdentityCoreV2 *identity=ifs_fs_identity_core_v2(core);
    const IfsFsFormatProfileOpsV2 *profile=(const void *)ifs_fs_group_v2(api,IFS_FS_GROUP_FORMAT_PROFILE);
    const IfsFsVolumeOpsV2 *vol=(const void *)ifs_fs_group_v2(api,IFS_FS_GROUP_VOLUME);
    IfsFsFormatProfileV2 fmt={.structure_bytes=sizeof fmt};
    if(!identity||!vol||!vol->format||!profile||profile->get_default(&fmt)||
        !ifs_fs_format_profile_v2_valid(&fmt)||fmt.recommended_bytes>UINT64_C(4294967296))return 4;
    if(argc==4){
        char *end=NULL;
        unsigned long index=strtoul(argv[3],&end,10);
        const IfsFsFormatChoicesOpsV2 *ops=ifs_fs_format_choices_v2(api);
        IfsFsFormatChoiceV2 choice={.structure_bytes=sizeof choice,
            .profile={.structure_bytes=sizeof fmt}};
        if(!ops||!*argv[3]||*end||index>=128||ops->get_choice((uint32_t)index,&choice)||
           !ifs_fs_format_choice_v2_valid(&choice)||choice.profile.recommended_bytes>UINT64_C(4294967296))return 4;
        fmt=choice.profile;
    }
    Image im={open(argv[2],O_CREAT|O_EXCL|O_NOFOLLOW|O_RDWR,0600),fmt.recommended_bytes};
    if(im.fd<0||ftruncate(im.fd,(off_t)im.size))return 5;
    IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof h,
        .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE|IFS_FS_HOST_CLOCK,
        .volume_bytes=im.size,.logical_sector_bytes=512,.physical_sector_bytes=512,
        .maximum_transfer_bytes=65536,.context=&im,.read_at=fetch,.write_at=save,
        .flush=sync_image,.allocate=alloc_bytes,.release=free_bytes,.random_bytes=entropy,
        .monotonic_ns=mono,.realtime_ns=real};
    /* These three signatureless layouts require an explicit format
     * choice. Remove it before testing identification on the new image. */
    if(!strcmp(api->format_id,"sysv")){
        const char *opt=fmt.format_variant==19?"pdp-s5-stateless":
            fmt.format_variant==21?"xenix-v7-le":fmt.format_variant==22?"xenix-v7-be":NULL;
        if(opt){
            h.options_format_id=api->format_id;
            h.options_data=opt; h.options_bytes=(uint32_t)strlen(opt);
        }
    }
    if(!ifs_fs_host_v2_valid(&h))return 6;
    int rc=vol->format(&h,fmt.format_variant,(fmt.flags&IFS_FS_FORMAT_ACCEPTS_LABEL)?"TEST":"",0);
    if(rc){fprintf(stderr,"%s format returned %d\n",api->format_id,rc);return 7;}
    if(sync_image(&im))return 8;
    if(identity->identify(&h)!=IFS_FS_INVALID)return 9;
    h.capabilities=IFS_FS_HOST_READ_ONLY | IFS_FS_HOST_CLOCK;
    h.write_at=NULL; h.flush=NULL;
    /* Strict validation receives the same explicit geometry as formatting. */
    uint32_t variant=0;
    if(core->probe(&h,&variant)!=IFS_FS_OK)return 13;
    h.options_format_id=NULL; h.options_data=NULL; h.options_bytes=0;
    for(unsigned sector=512;sector<=4096;sector*=8){
        if(im.size%sector)continue;
        h.logical_sector_bytes=h.physical_sector_bytes=sector;
        h.read_at=fetch;
        if(identity->identify(&h)!=IFS_FS_OK)return 10;
        h.read_at=fail_read;
        if(identity->identify(&h)!=IFS_FS_IO_ERROR)return 11;
    }
    if(close(im.fd))return 12;
    dlclose(so);
    return 0;
}
