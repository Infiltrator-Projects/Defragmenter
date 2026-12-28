/* SPDX-License-Identifier: GPL-3.0-or-later
 * Exercise one already authenticated hosted Common V2 module. All block
 * callbacks use a new, anonymous file. There is no device/path argument.
 * Check persistent namespace changes and file contents after closing the writer.
 */
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#include <infiltratr/filesystem_module_v2.h>
#include <infiltratr/filesystem_format_choices_v2.h>
#include <dlfcn.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/random.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    int fd;
    uint64_t bytes, reads, writes;
    uint32_t sector;
    int violation;
} Disk;

static int transfer(Disk *d,uint64_t at,void *buf,uint32_t n,int writing)
{
    if(!buf || !n || at>d->bytes || n>d->bytes-at || at%d->sector ||
       n%d->sector || n>1048576u) {
        d->violation=1;
        return -1;
    }
    if(writing)++d->writes;else ++d->reads;
    const ssize_t done=writing ? pwrite(d->fd,buf,n,(off_t)at)
                               : pread(d->fd,buf,n,(off_t)at);
    return done==(ssize_t)n?0:-1;
}
static int read_at(void *d,uint64_t at,void *buf,uint32_t n)
{return transfer(d,at,buf,n,0);}
static int write_at(void *d,uint64_t at,const void *buf,uint32_t n)
{return transfer(d,at,(void *)buf,n,1);}
static int flush(void *d){return fdatasync(((Disk *)d)->fd);}
static void *allocate(void *d,size_t n){(void)d;return malloc(n);}
static void release(void *d,void *p){(void)d;free(p);}
static int entropy(void *d,void *buf,uint32_t n)
{
    (void)d;
    unsigned char *p=buf;
    while(n) {
        ssize_t done=getrandom(p,n,0);
        if(done<0 && errno==EINTR)continue;
        if(done<=0)return -1;
        p+=done;n-=(uint32_t)done;
    }
    return 0;
}
static uint64_t now(clockid_t id)
{
    struct timespec t;
    if(clock_gettime(id,&t))abort();
    return (uint64_t)t.tv_sec*1000000000u+(uint64_t)t.tv_nsec;
}
static uint64_t mono(void *ctx){(void)ctx;return now(CLOCK_MONOTONIC);}
static uint64_t real(void *ctx){(void)ctx;return now(CLOCK_REALTIME);}
#define TRY(name,op) do { int rc_=(op); \
    if(rc_ || d.violation){printf("FAILED:%s:%d:%d\n",name,rc_,d.violation);return 1;} \
    printf("%s ",name); } while(0)
static int names(const IfsFsCoreOpsV2 *c,void *volume,const char *path,int expect_file)
{
    unsigned files=0,neighbours=0;
    for(uint32_t i=0;i<65536u;i++){
        char buf[1024];memset(buf,255,sizeof buf);
        IfsFsEntryV2 e={.structure_bytes=sizeof e,.name=buf,.name_capacity=sizeof buf};
        int rc=c->directory_entry(volume,path,i,&e);
        if(rc==IFS_FS_END)return neighbours==1&&files==(unsigned)expect_file?0:1;
        if(rc||!memchr(buf,0,sizeof buf))return 1;
        if(!strcasecmp(buf,"TEST.BIN"))return 1;
        if(!strcasecmp(buf,"PROOF.BIN")){
            if(e.type!=IFS_FS_ENTRY_FILE||e.size_bytes!=16384)return 1;
            files++;
        }
        if(!strcasecmp(buf,"KEEP.BIN")){
            if(e.type!=IFS_FS_ENTRY_FILE)return 1;
            neighbours++;
        }
    }
    return 1;
}
static int exercise(char **argv,uint32_t selector)
{
    const uint32_t sector=(uint32_t)strtoul(argv[3],NULL,10);
    const uint32_t physical=!strcmp(argv[3],"512e")?4096u:sector;
    if(strcmp(argv[3],"512")&&strcmp(argv[3],"512e")&&strcmp(argv[3],"4096"))return 2;
    void *so=dlopen(argv[1],RTLD_LOCAL|RTLD_NOW);
    if(!so){fprintf(stderr,"%s\n",dlerror());return 2;}
    void *sym=dlsym(so,IFS_FS_COMMON_EXPORT_V2);
    IfsFsModuleApiEntryV2 entry=NULL;
    if(!sym || sizeof entry != sizeof sym)return 2;
    memcpy(&entry,&sym,sizeof entry);
    const IfsFsModuleApiV2 *api=entry();
    if(!ifs_fs_api_v2_valid(api,argv[2])){
        fprintf(stderr,"Unexpected module %s\n",api && api->format_id?api->format_id:"(null)");return 2;
    }
    const IfsFsCoreOpsV2 *c=(const void *)ifs_fs_group_v2(api,IFS_FS_GROUP_CORE);
    const IfsFsVolumeOpsV2 *v=(const void *)ifs_fs_group_v2(api,IFS_FS_GROUP_VOLUME);
    const IfsFsFormatProfileOpsV2 *f=(const void *)ifs_fs_group_v2(api,IFS_FS_GROUP_FORMAT_PROFILE);
    FILE *tmp=tmpfile();
    if(!tmp)return 2;
    Disk d={.fd=fileno(tmp),.bytes=128u*1024*1024,.sector=sector};
    IfsFsFormatProfileV2 p={.structure_bytes=sizeof p};
    const int can_format=f && f->get_default && v && v->format;
    printf("caps=%" PRIx64 " ",c->header.capabilities);
    if(can_format) {
        TRY("profile",f->get_default(&p));
        if(!ifs_fs_format_profile_v2_valid(&p))return 2;
        d.bytes=p.recommended_bytes;
        if(d.bytes>UINT64_C(2147483648))d.bytes=p.minimum_bytes;
    }
    /* Selector 0 always tests the published default on the advertised size.
     * Some native formats have multiple inputs for one probe identity. */
    static const uint32_t sysv_probes[33]={
        0,1,2,3,4,1,2,3,4,1,2,3,4,5,6,7,8,9,10,16,17,18,19,
        10,11,11,10,11,12,14,20,20,20
    };
    const int sysv=!strcmp(api->format_id,"sysv");
    const int cpm=!strcmp(api->format_id,"cpm");
    const int qnx=!strcmp(api->format_id,"qnx6");
    const int hfs=!strcmp(api->format_id,"hfsplus");
    const int minix=!strcmp(api->format_id,"minix1")?1:!strcmp(api->format_id,"minix2")?2:0;
    if(cpm||qnx||hfs||minix){
        /* Validate each advertised choice, including shapes that must be
         * rejected before the first write on a larger logical sector. */
        static const uint32_t qnx_ids[]={1,2,4,5,6,7,8,9};
        static const uint32_t cpm_ids[]={1,2,5,6};
        static const uint32_t hfs_ids[]={0x10004,4,5,0x10005,0x20005,0x30005};
        const unsigned count=qnx?8u:cpm?4u:hfs?6u:2u;
        const IfsFsFormatChoicesOpsV2 *ops=ifs_fs_format_choices_v2(api);
        IfsFsFormatChoiceV2 choice={.structure_bytes=sizeof choice};
        if(!can_format||!ops||selector>=count)return 1;
        const unsigned input=qnx?qnx_ids[selector]:cpm?cpm_ids[selector]:
            hfs?hfs_ids[selector]:selector?30u:(unsigned)minix;
        const unsigned probe=hfs?(selector<2?4u:5u):minix?(unsigned)minix:1u+(selector&1u);
        const unsigned block=qnx?(selector<2?4096u:512u<<((selector-2u)/2u)):
            cpm?(selector%2?2048u:1024u):hfs?4096u:1024u;
        TRY("format-choice",ops->get_choice(selector,&choice));
        if(!ifs_fs_format_choice_v2_valid(&choice)||choice.profile.format_variant!=input||
           choice.profile.probe_variant!=probe||choice.alternate_probe_variant!=probe||
           choice.profile.exact_block_bytes!=block)return 1;
        if(!selector&&(p.format_variant!=input||p.probe_variant!=probe||
            p.recommended_bytes!=choice.profile.recommended_bytes))return 1;
        if(selector)p=choice.profile;
        if(ops->get_choice(count,&choice)!=IFS_FS_END)return 1;
        d.bytes=p.recommended_bytes;
        if(cpm&&d.bytes!=(selector%2?737280u:184320u))return 1;
        printf("choice=%u input=%u probe=%u block=%u ",selector,input,probe,block);
    }
    const int swap0=!strcmp(api->format_id,"swap0");
    const int swap=swap0||!strcmp(api->format_id,"swap");
    uint32_t alternate=0;
    if(selector){
        if(!can_format)return 1;
        if(sysv){
            if(selector>32)return 2;
            static const uint32_t block_bytes[32]={
                1024,1024,1024,1024,512,512,512,512,2048,2048,2048,2048,512,512,512,1024,
                1024,1024,512,512,512,512,512,512,1024,2048,2048,1024,1024,512,1024,2048
            };
            const IfsFsFormatChoicesOpsV2 *ops=ifs_fs_format_choices_v2(api);
            IfsFsFormatChoiceV2 choice={.structure_bytes=sizeof choice};
            if(!ops)return 1;
            TRY("sysv-choice",ops->get_choice(selector-1u,&choice));
            if(!ifs_fs_format_choice_v2_valid(&choice) ||
               choice.profile.format_variant!=selector ||
               choice.profile.exact_block_bytes!=block_bytes[selector-1u] ||
               choice.profile.probe_variant!=sysv_probes[selector] ||
               choice.alternate_probe_variant!=sysv_probes[selector])return 1;
            p=choice.profile;
            if(selector==32 && ops->get_choice(32,&choice)!=IFS_FS_END)return 1;
            p.flags &= ~IFS_FS_FORMAT_ACCEPTS_LABEL;
            d.bytes=UINT64_C(1024)*1024;
        }else if(!strcmp(api->format_id,"ofs") || !strcmp(api->format_id,"ffs") ||
                 !strcmp(api->format_id,"pfs3") || !strcmp(api->format_id,"vmfs")){
            const int pfs=!strcmp(api->format_id,"pfs3");
            const int vmfs=!strcmp(api->format_id,"vmfs");
            const unsigned count=(pfs||vmfs)?2u:4u;
            const unsigned expected=vmfs?5u:pfs?selector+1u:
                2u*selector+(!strcmp(api->format_id,"ffs")?1u:0u);
            const IfsFsFormatChoicesOpsV2 *ops=ifs_fs_format_choices_v2(api);
            IfsFsFormatChoiceV2 choice={.structure_bytes=sizeof choice};
            if(!ops || selector>=count)return 1;
            TRY("format-choice",ops->get_choice(selector,&choice));
            if(!ifs_fs_format_choice_v2_valid(&choice) ||
                choice.profile.format_variant!=expected ||
                choice.profile.probe_variant!=expected)return 1;
            p=choice.profile;
            d.bytes=p.recommended_bytes;
            if(selector+1u==count && ops->get_choice(count,&choice)!=IFS_FS_END)return 1;
        }else if(cpm||hfs||qnx||minix){
            /* The exact provider choice was checked above. */
        }else if(swap){
            const IfsFsFormatChoicesOpsV2 *ops=ifs_fs_format_choices_v2(api);
            IfsFsFormatChoiceV2 choice={.structure_bytes=sizeof choice};
            if(!ops)return 1;
            TRY("swap-choice",ops->get_choice(selector-1,&choice));
            if(!ifs_fs_format_choice_v2_valid(&choice))return 1;
            p=choice.profile;
            alternate=choice.alternate_probe_variant;
            d.bytes=16ull*p.exact_block_bytes;
            if(selector==(swap0?15u:10u)){
                choice.structure_bytes=sizeof choice;
                if(ops->get_choice(selector,&choice)!=IFS_FS_END)return 1;
            }
        }else return 2;
        printf("format=%" PRIu32 " ",p.format_variant);
    }
    if(!d.bytes || d.bytes>UINT64_C(8589934592) || d.bytes%sector ||
       ftruncate(d.fd,(off_t)d.bytes))return 2;
    IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof h,
        .capabilities=IFS_FS_HOST_READ_ONLY|IFS_FS_HOST_CLOCK,.context=&d,
        .volume_bytes=d.bytes,.logical_sector_bytes=sector,.physical_sector_bytes=physical,
        .maximum_transfer_bytes=1048576,.read_at=read_at,.allocate=allocate,.release=release,
        .monotonic_ns=mono,.realtime_ns=real,.random_bytes=entropy};
    if(!ifs_fs_host_v2_valid(&h))return 2;
    uint32_t variant=0;
    int blank=c->probe(&h,&variant);
    if(blank!=IFS_FS_NOT_FOUND || d.writes || d.violation){
        printf("FAILED:blank:%d:%d\n",blank,d.violation);return 1;
    }
    printf("blank=%d reads=%" PRIu64 " ",blank,d.reads);
    if(!can_format){puts("NO_DEFAULT_FORMAT");return 3;}
    h.write_at=write_at;h.flush=flush;
    h.capabilities=IFS_FS_HOST_CLOCK|IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE;
    if(sysv){
        const char *opt=selector==19?"pdp-s5-stateless":selector==21?"xenix-v7-le":
                        selector==22?"xenix-v7-be":NULL;
        if(opt){
            h.options_format_id="sysv";
            h.options_data=opt;
            h.options_bytes=(uint32_t)strlen(opt);
        }
    }
    if(qnx&&sector>p.exact_block_bytes){
        if(v->format(&h,p.format_variant,"QA",0)!=IFS_FS_UNSUPPORTED||d.writes||d.violation)return 1;
        puts("incompatible block/sector geometry rejected without writes PASS");
        fclose(tmp);return dlclose(so)!=0;
    }
    TRY("format",v->format(&h,p.format_variant,
                           (p.flags&IFS_FS_FORMAT_ACCEPTS_LABEL)?"QA":NULL,0));
    if(!d.writes)return 1;
    if(!strcmp(api->format_id,"omfs")){
        static const unsigned char geometry[8]={0,0,16,0,0,0,0,2}; /* BE32 4096, two mirrors */
        unsigned char raw[12];
        if(pread(d.fd,raw,sizeof raw,276)!=(ssize_t)sizeof raw ||
           memcmp(raw,geometry,sizeof geometry) || raw[8] || raw[9] || raw[11])return 1;
        const unsigned system_block=raw[10]*256u;
        if(system_block!=(sector<2048u?2048u:sector))return 1;
        printf("omfs-system=%u ",system_block);
    }
    if(!strcmp(api->format_id,"hfs")){
        unsigned char primary[30],alternate_mdb[30];
        if(pread(d.fd,primary,sizeof primary,1024)!=(ssize_t)sizeof primary ||
           pread(d.fd,alternate_mdb,sizeof alternate_mdb,(off_t)d.bytes-1024)!=(ssize_t)sizeof alternate_mdb ||
           memcmp(primary,alternate_mdb,sizeof primary))return 1;
        const unsigned bitmap=(primary[14]*256u+primary[15])*512u;
        const unsigned heap=(primary[28]*256u+primary[29])*512u;
        if(bitmap<4096u || bitmap>=heap)return 1;
        printf("hfs-bitmap=%u ",bitmap);
    }
    if(hfs){
        unsigned char vh[8];
        if(pread(d.fd,vh,8,1024)!=8||vh[0]!='H'||vh[1]!=(selector<2?'+':'X')||
           vh[2]||vh[3]!=p.probe_variant||!!(vh[6]&0x20u)!=(selector==0||selector==3||selector==5))return 1;
    }
    if(cpm){
        unsigned char dir[128];
        if(pread(d.fd,dir,128,selector%2?9216:4608)!=128||
           dir[0]!=0x20||dir[12]!=(selector>=2?17:1)||dir[96]!=(selector>=2?0x21:0xe5))return 1;
    }
    if(minix){
        unsigned char magic[2];
        unsigned expected=minix==1?(selector?0x138fu:0x137fu):(selector?0x2478u:0x2468u);
        if(pread(d.fd,magic,2,1040)!=2||(magic[0]|(unsigned)magic[1]<<8)!=expected)return 1;
    }
    TRY("probe",c->probe(&h,&variant));
    if(variant!=p.probe_variant && (!alternate || variant!=alternate)){
        printf("unexpected probe %" PRIu32 ", expected %" PRIu32 "\n",variant,p.probe_variant);
        return 1;
    }
    if(swap){
        if(c->mount||c->header.capabilities!=IFS_FS_CORE_PROBE||p.layout!=IFS_FS_LAYOUT_NO_NAMESPACE)return 1;
        puts("swap signature PASS");fclose(tmp);return dlclose(so)!=0;
    }
    if((c->header.capabilities&IFS_FS_CORE_ALL)!=IFS_FS_CORE_ALL)return 1;
    IfsFsVolumeInfoV2 info={.structure_bytes=sizeof info};
    void *vol=NULL;
    const char *a=cpm?"/03/TEST.BIN":"/TEST.BIN";
    const char *b=cpm?"/03/PROOF.BIN":"/PROOF.BIN";
    const char *k=cpm?"/03/KEEP.BIN":"/KEEP.BIN";
    unsigned char data[16384],got[sizeof data];
    for(unsigned i=0;i<sizeof data;i++)data[i]=(unsigned char)(187*i+19);
    char name[256];
    IfsFsEntryV2 e={.structure_bytes=sizeof e,.name=name,.name_capacity=sizeof name};
    TRY("mount",c->mount(&h,&vol,&info));
    const unsigned native_block=!strcmp(api->format_id,"ffs")?sector:
        !strcmp(api->format_id,"udf")?(sector<2048u?2048u:sector):0;
    if(native_block){
        if(info.block_bytes!=native_block || info.variant!=variant)return 1;
        printf("native-block=%u ",native_block);
    }
    if((qnx||hfs||cpm||minix)&&info.variant!=variant)return 1;
    if((qnx||cpm||hfs)&&info.block_bytes!=p.exact_block_bytes)return 1;
    if(minix&&info.max_name_bytes!=(selector?30u:14u))return 1;
    TRY("create",c->create(vol,a,IFS_FS_ENTRY_FILE));
    TRY("write",c->write(vol,a,0,data,sizeof data));
    if(hfs){
        int lower=c->stat(vol,"/test.bin",&e);
        if(lower!=((selector==2||selector==3)?IFS_FS_NOT_FOUND:IFS_FS_OK))return 1;
    }
    TRY("sibling",c->create(vol,k,IFS_FS_ENTRY_FILE));
    TRY("preserve",c->write(vol,k,0,"KEEP",4));
    /* Some formats implement replacement and others refuse a collision.
     * Accept only a complete replacement or two intact original files. */
    int collision=c->rename(vol,a,k);
    if(!collision){
        if(c->stat(vol,a,&e)!=IFS_FS_NOT_FOUND)return 1;
        TRY("replace-read",c->read(vol,k,0,got,sizeof got));
        TRY("replace-check",memcmp(got,data,sizeof got));
        TRY("restore-source",c->rename(vol,k,a));
        TRY("restore-sibling",c->create(vol,k,IFS_FS_ENTRY_FILE));
        TRY("restore-data",c->write(vol,k,0,"KEEP",4));
    }else{
        TRY("kept-destination",c->read(vol,k,0,got,4));
        TRY("kept-data",memcmp(got,"KEEP",4));
    }
    TRY("rename",c->rename(vol,a,b));
    if(c->stat(vol,a,&e)!=IFS_FS_NOT_FOUND){puts("old name visible");return 1;}
    const unsigned cut=cpm?4224:4097;
    TRY("renamed-read",c->read(vol,b,0,got,sizeof got));
    TRY("renamed-data",memcmp(got,data,sizeof got));
    TRY("shrink",c->truncate(vol,b,cut));
    TRY("stat",c->stat(vol,b,&e));
    if(e.size_bytes!=cut){printf("size=%" PRIu64 "\n",e.size_bytes);return 1;}
    TRY("close",c->unmount(vol));vol=NULL;
    TRY("reopen",c->mount(&h,&vol,&info));
    TRY("grow",c->truncate(vol,b,sizeof data));
    memset(data+cut,0,sizeof data-cut);
    TRY("read",c->read(vol,b,0,got,sizeof got));
    TRY("compare",memcmp(data,got,sizeof data));
    TRY("list-renamed",names(c,vol,cpm?"/03":"/",1));
    TRY("remove",c->remove(vol,b));
    if(c->stat(vol,b,&e)!=IFS_FS_NOT_FOUND){puts("removed file visible");return 1;}
    TRY("recreate",c->create(vol,b,IFS_FS_ENTRY_FILE));
    TRY("write-again",c->write(vol,b,0,data,512));
    TRY("empty",c->truncate(vol,b,0));
    TRY("stat-empty",c->stat(vol,b,&e));
    if(e.size_bytes)return 1;
    TRY("remove-again",c->remove(vol,b));
    const int ofs_mode=!strcmp(api->format_id,"ofs");
    const int nested=ofs_mode||!strcmp(api->format_id,"ffs")||
                     !strcmp(api->format_id,"pfs3")||!strcmp(api->format_id,"sfs")||
                     !strcmp(api->format_id,"sfs2");
    const unsigned preceding=!strcmp(api->format_id,"pfs3")?8u:
        (!strcmp(api->format_id,"sfs")||!strcmp(api->format_id,"sfs2"))?31u:0u;
    if(nested){
        TRY("mkdir-efi",c->create(vol,"/EFI",IFS_FS_ENTRY_DIRECTORY));
        TRY("mkdir-stage",c->create(vol,"/STAGE",IFS_FS_ENTRY_DIRECTORY));
        /* Force a second directory block before appending the kernel.
         * The entire directory will move to a new parent before remount. */
        char pad[115]="/STAGE/";
        memset(pad+7,'X',107);pad[114]=0;
        for(unsigned j=0;j<preceding;j++){
            pad[7]=(char)('A'+j/26);pad[8]=(char)('A'+j%26);
            TRY("directory-growth",c->create(vol,pad,IFS_FS_ENTRY_FILE));
        }
        TRY("create-kernel",c->create(vol,"/stage/kernel.efi",IFS_FS_ENTRY_FILE));
        TRY("write-kernel",c->write(vol,"/STAGE/KERNEL.EFI",0,data,sizeof data));
        TRY("move-tree",c->rename(vol,"/STAGE","/EFI/Boot"));
        if(c->stat(vol,"/STAGE",&e)!=IFS_FS_NOT_FOUND)return 1;
        const uint64_t before=d.writes;
        const int cycle=c->rename(vol,"/EFI","/efi/boot/cycle");
        if(cycle!=(ofs_mode?IFS_FS_ACCESS:IFS_FS_INVALID)||before!=d.writes){
            fprintf(stderr,"cycle refusal rc=%d writes=%" PRIu64 "\n",cycle,d.writes-before);
            return 1;
        }
        const int nonempty=c->remove(vol,"/efi/boot");
        if(nonempty!=(ofs_mode?IFS_FS_ACCESS:IFS_FS_BUSY)||before!=d.writes){
            fprintf(stderr,"nonempty refusal rc=%d writes=%" PRIu64 "\n",nonempty,d.writes-before);
            return 1;
        }
    }
    TRY("unmount",c->unmount(vol));vol=NULL;
    h.capabilities=IFS_FS_HOST_READ_ONLY|IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_CLOCK;
    h.write_at=NULL;h.flush=NULL;
    const uint64_t count=d.writes;
    TRY("remount",c->mount(&h,&vol,&info));
    if(native_block && (info.block_bytes!=native_block || info.variant!=variant))return 1;
    if(c->stat(vol,a,&e)!=IFS_FS_NOT_FOUND||c->stat(vol,b,&e)!=IFS_FS_NOT_FOUND)return 1;
    TRY("list-deleted",names(c,vol,cpm?"/03":"/",0));
    if(nested){
        TRY("list-boot",c->directory_entry(vol,"/efi",0,&e));
        if(e.type!=IFS_FS_ENTRY_DIRECTORY||strcmp(name,"Boot"))return 1;
        if(preceding){
            TRY("list-tail",c->directory_entry(vol,"/EFI/Boot",preceding,&e));
            if(e.type!=IFS_FS_ENTRY_FILE||strcmp(name,"kernel.efi"))return 1;
            if(c->directory_entry(vol,"/efi/boot",preceding+1,&e)!=IFS_FS_END)return 1;
            printf("directory-prefix=%u ",preceding);
        }
        TRY("kernel",c->read(vol,"/EFI/BOOT/KERNEL.EFI",0,got,sizeof got));
        TRY("kernel-bytes",memcmp(got,data,sizeof data));
        if(c->create(vol,"/EFI/boot/blocked",IFS_FS_ENTRY_FILE)!=IFS_FS_ACCESS)return 1;
        printf("nested-remount-pass ");
    }
    TRY("sibling-read",c->read(vol,k,0,got,4));
    TRY("sibling-compare",memcmp("KEEP",got,4));
    if(!c->remove(vol,k)||!c->rename(vol,k,a)||!c->truncate(vol,k,0))return 1;
    if(v->check){
        uint64_t errors=0;
        TRY("check",v->check(vol,0,&errors));
        if(errors)return 1;
    }
    TRY("close",c->unmount(vol));
    if(count!=d.writes||dlclose(so))return 1;
    printf("reads=%" PRIu64 " writes=%" PRIu64 " PASS\n",d.reads,d.writes);
    fclose(tmp);return 0;
}

int main(int argc,char **argv)
{
    if(argc!=4)return 2;
    setvbuf(stdout,NULL,_IONBF,0);
    const unsigned choices=!strcmp(argv[2],"sysv")?32u:
                           !strcmp(argv[2],"ofs")?3u:
                           !strcmp(argv[2],"ffs")?3u:
                           !strcmp(argv[2],"pfs3")?1u:
                           !strcmp(argv[2],"vmfs")?1u:
                           !strcmp(argv[2],"qnx6")?7u:
                           !strcmp(argv[2],"hfsplus")?5u:
                           !strcmp(argv[2],"cpm")?3u:
                           (!strcmp(argv[2],"minix1")||!strcmp(argv[2],"minix2"))?1u:
                           !strcmp(argv[2],"swap0")?15u:
                           !strcmp(argv[2],"swap")?10u:0u;
    for(unsigned i=0;i<=choices;++i){
        int rc=exercise(argv,i);
        if(rc){
            fprintf(stderr,"%s sector=%s selector=%u failed (%d)\n",argv[2],argv[3],i,rc);
            return rc;
        }
    }
    printf("%s sector=%s default and %u additional selectors PASS\n",argv[2],argv[3],choices);
    return 0;
}
