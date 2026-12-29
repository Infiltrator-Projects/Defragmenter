/* SPDX-License-Identifier: GPL-3.0-or-later
 * Test the production catalogue implementation, not the fixed CI corpus. */
#include "test_media.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"catalogue line %d: %s\n",__LINE__,#x);return 1;}}while(0)
/* Disposable sparse storage for the actual dispatch path. Only the mock
 * providers implement partition operations. No block device is opened. */
typedef struct { FILE *stream; unsigned writes, flushes, corrupt; } DiskImage;
static int read_range(void *context,uint64_t offset,void *data,uint32_t n)
{
    DiskImage *image=context;
    if (fseek(image->stream,(long)offset,SEEK_SET) ||
        fread(data,1,n,image->stream)!=n) return -1;
    if (image->corrupt) ((unsigned char *)data)[0]^=1u;
    return 0;
}
static int write_range(void *context,uint64_t offset,const void *data,uint32_t n)
{
    DiskImage *image=context;
    ++image->writes;
    return fseek(image->stream,(long)offset,SEEK_SET) ||
           fwrite(data,1,n,image->stream)!=n;
}
static int flush_image(void *context)
{
    DiskImage *image=context;
    ++image->flushes;
    return fflush(image->stream);
}
static int test_bytes(void *unused, void *data, uint32_t n)
{
    (void)unused;
    for (uint32_t i=0;i<n;++i) ((unsigned char *)data)[i]=(unsigned char)(i*13u+1u);
    return 0;
}
static int exercise_table(uint32_t sector, size_t n)
{
    const uint64_t bytes=ldtm_required_capacity_bytes();
    IfsPartitionV2 slots[LDTM_SPEC_LIMIT];
    CHECK(ldtm_partition_plan(bytes,sector,slots,n-1u)!=0);
    CHECK(ldtm_partition_plan(512u*LDTM_MIB,sector,slots,n)!=0);
    CHECK(ldtm_partition_plan(bytes,sector,slots,n)==0);
    for (size_t i=0;i<n;++i) {
        CHECK(slots[i].offset==LDTM_MIB+i*512u*LDTM_MIB);
        CHECK(slots[i].bytes==512u*LDTM_MIB);
        CHECK(!strcmp(slots[i].name,ldtm_specs()[i].label));
    }
    DiskImage disk={.stream=tmpfile()};
    CHECK(disk.stream);
    IfsPartitionHostV2 h={.structure_bytes=sizeof h,.capacity=bytes,
        .sector=sector,.physical_sector=4096,.context=&disk,.read_at=read_range,
        .write_at=write_range,.flush=flush_image,.random_bytes=test_bytes,
        .workspace_bytes=ifs_partition_workspace_v2(sector)};
    h.workspace=malloc(h.workspace_bytes);
    CHECK(h.workspace);
    CHECK(ldtm_partition_create(&h,slots,n)!=0 && !disk.writes);
    h.flags=IFS_PARTITION_V2_EXCLUSIVE;
    slots[0].offset+=sector;
    CHECK(ldtm_partition_create(&h,slots,n)!=0 && !disk.writes);
    slots[0].offset-=sector;
    disk.corrupt=1;
    CHECK(ldtm_partition_create(&h,slots,n)!=0 && disk.writes==1 && disk.flushes==1);
    disk.corrupt=0;
    CHECK(ldtm_partition_create(&h,slots,n)==0 && disk.writes==3 && disk.flushes==3);
    unsigned char header[92],entries[256];
    CHECK(!read_range(&disk,sector,header,sizeof header) && !memcmp(header,"EFI PART",8));
    CHECK(!read_range(&disk,bytes-sector,header,sizeof header) && !memcmp(header,"EFI PART",8));
    CHECK(!read_range(&disk,2u*sector,entries,sizeof entries) && n<=2u);
    for (size_t i=0;i<n;++i) {
        const unsigned char *e=entries+128u*i;
        uint64_t first=0,last=0;
        for (unsigned j=0;j<8u;++j) {
            first|=(uint64_t)e[32u+j]<<(8u*j);
            last|=(uint64_t)e[40u+j]<<(8u*j);
        }
        CHECK(first*sector==slots[i].offset && (last-first+1u)*sector==slots[i].bytes);
        for (size_t j=0;j<strlen(slots[i].name);++j)
            CHECK(e[56u+2u*j]==(unsigned char)slots[i].name[j] && !e[57u+2u*j]);
    }
    CHECK(!fclose(disk.stream));
    free(h.workspace);
    return 0;
}
int main(int argc,char **argv)
{
    CHECK(argc>=2);
    LdtmFilesystemSpec small={.size_mib=127u,.payload_mib=63u};
    LdtmFragmentProfile profile=ldtm_fragment_profile(&small);
    CHECK(profile.files==8u && profile.chunk_kib==640u);
    CHECK(ldtm_target_payload_bytes(&small)==UINT64_C(65536000));
    CHECK(ldtm_target_payload_bytes(&small)<=(uint64_t)small.payload_mib*LDTM_MIB);
    small.payload_mib=200u;
    CHECK(ldtm_target_payload_bytes(&small)==200u*LDTM_MIB);
    size_t n=(size_t)strtoul(argv[1],NULL,10);
    CHECK(ldtm_spec_count()==n);
    char digest[65],detail[256];
    if(!n){
        CHECK(ldtm_catalogue_fingerprint(digest)!=0);
        IfsPartitionV2 first;
        CHECK(ldtm_partition_plan(LDTM_GIB,512u,&first,1u)!=0);
        CHECK(!ldtm_required_modules_available(detail,sizeof detail));
        return 0;
    }
    const LdtmFilesystemSpec *s=ldtm_find_spec("future-native-provider");
    CHECK(s&&s->size_mib==512u&&s->payload_mib==0u&&s->creator==LDTM_CREATOR_NO_NAMESPACE);
    CHECK(!strcmp(s->label,"LD_FUTURE-NATIVE-PROVIDER"));
    CHECK(!ldtm_find_spec("fat12"));
    CHECK(ldtm_catalogue_fingerprint(digest)==0&&strlen(digest)==64u);
    if(argc>2&&!strcmp(argv[2],"manual")){
        CHECK(!ldtm_find_spec("testv2"));
        CHECK(ldtm_provider_count()==2u);
        CHECK(ldtm_blocked_provider_count()==1u);
        CHECK(strstr(ldtm_blocked_provider_detail(0),"testv2"));
        CHECK(ldtm_required_modules_available(detail,sizeof detail));
    }else{
        CHECK(ldtm_required_modules_available(detail,sizeof detail));
        CHECK(ldtm_allocated_capacity_bytes()==n*512u*LDTM_MIB);
        if(n==2u){
            const LdtmFilesystemSpec *long_id=ldtm_find_spec("a-very-long-future-native-provider-identifier-for-gpt");
            CHECK(long_id&&strlen(long_id->label)==36u&&!strncmp(long_id->label,"LD_H",4));
            CHECK(!strcmp(ldtm_specs()[0].key,long_id->key));
        }
    }
    CHECK(!exercise_table(512u,n));
    CHECK(!exercise_table(4096u,n));
    puts(digest);return 0;
}
