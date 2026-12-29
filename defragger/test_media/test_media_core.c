// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_media_raw.h"
#include "filesystem_module_host.h"

#include "infiltratr/core.h"
#include "infiltratr/posix.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <openssl/evp.h>

const LdtmFilesystemSpec *ldtm_find_spec(const char *key) {
    size_t index;
    if (key == NULL) return NULL;
    for (index = 0U; index < ldtm_spec_count(); ++index) {
        if (strcmp(ldtm_specs()[index].key, key) == 0) return &ldtm_specs()[index];
    }
    return NULL;
}

uint64_t ldtm_allocated_capacity_bytes(void) {
    size_t index;
    uint64_t total = 0U;
    for (index = 0U; index < ldtm_spec_count(); ++index) {
        total += ldtm_image_bytes(&ldtm_specs()[index]);
    }
    return total;
}

uint64_t ldtm_required_capacity_bytes(void) {
    return ldtm_allocated_capacity_bytes() + LDTM_GIB;
}

LdtmFragmentProfile ldtm_fragment_profile(const LdtmFilesystemSpec *spec)
{
    LdtmFragmentProfile profile = {
        .files = LDTM_TARGET_FILE_COUNT,
        .chunks = 30U,
        .chunk_kib = 2048U,
        .directory_initial = 0U,
        .directory_second = 0U,
        .file_chunks = {2U, 3U, 5U, 8U, 13U, 17U, 22U, 30U},
    };
    /* Preserve the same eight-file workload shape, but scale its chunks
     * to the provider's selected payload budget. The chunk counts sum to
     * 100. Round down to a 64 KiB multiple where possible; the independent
     * extent and byte verifiers still have to prove the resulting corpus. */
    if(spec && spec->image_kib)profile.chunk_kib=1u;
    else if(spec && spec->payload_mib && spec->payload_mib<200u){
        uint32_t kib=(spec->payload_mib*1024u)/100u;
        if(kib>=64u)kib-=kib%64u;
        profile.chunk_kib=kib;
    }
    return profile;
}

uint32_t ldtm_profile_file_chunks(const LdtmFragmentProfile *profile,
                                  size_t file_index) {
    if (profile == NULL || file_index >= profile->files ||
        file_index >= LDTM_TARGET_FILE_COUNT)
        return 0U;
    return profile->file_chunks[file_index] != 0U
        ? profile->file_chunks[file_index] : profile->chunks;
}

uint64_t ldtm_profile_file_bytes(const LdtmFragmentProfile *profile,
                                 size_t file_index) {
    return (uint64_t)ldtm_profile_file_chunks(profile, file_index) *
           (uint64_t)profile->chunk_kib * UINT64_C(1024);
}

uint64_t ldtm_profile_payload_bytes(const LdtmFragmentProfile *profile) {
    if (profile == NULL) return 0U;
    uint64_t total = 0U;
    for (size_t file = 0U; file < profile->files; ++file)
        total += ldtm_profile_file_bytes(profile, file);
    return total;
}

uint64_t ldtm_target_payload_bytes(const LdtmFilesystemSpec *spec) {
    if (spec == NULL || (!spec->image_kib && spec->payload_mib == 0U)) return 0U;
    const LdtmFragmentProfile profile = ldtm_fragment_profile(spec);
    return ldtm_profile_payload_bytes(&profile);
}

typedef struct {
    const LdtmFilesystemSpec *spec;
    uint64_t capacity, end;
    uint32_t sector, count;
    IfsPartitionV2 *slot;
    const IfsPartitionV2 *table;
    const IfsPartitionHostV2 *host;
} LdtmPartitionCall;

/* Common's loader owns the module lifetime. Do not retain an entry point
 * or immutable descriptor once the loader callback has returned. */
static int partition_call(const IfsDefragHostV2 *unused, void *symbol, void *opaque)
{
    (void)unused;
    LdtmPartitionCall *call = opaque;
    IfsFsModuleApiEntryV2 entry = NULL;
    _Static_assert(sizeof entry == sizeof symbol, "Common V2 entry width");
    memcpy(&entry, &symbol, sizeof entry);
    const IfsFsModuleApiV2 *api = entry ? entry() : NULL;
    if (!api || !ifs_fs_api_v2_valid(api, call->spec->key) ||
        !(api->runtime_profiles & IFS_FS_PROFILE_HOSTED)) return -1;
    const IfsPartitionModuleV2 *ops = ifs_fs_partition_v2(api);
    if (!ops) {
        fprintf(stderr, "%s: installed driver lacks Common V2 partition support\n", call->spec->key);
        return -1;
    }
    if (call->host)
        return ops->create_partitions(call->host, call->table, call->count);
    return ops->plan_partition(api, call->capacity, call->sector, call->end, call->slot);
}

static int partition_dispatch(LdtmPartitionCall *call)
{
    char module[64];
    const char *id = call->spec->key;
    if (!id || ifs_filesystem_module_find_readonly_v2(id, module, sizeof module)) return -1;
    return ifs_filesystem_module_call(id, module, IFS_FS_COMMON_EXPORT_V2, partition_call, call);
}

int ldtm_partition_plan(uint64_t capacity, uint32_t sector, IfsPartitionV2 *slots, size_t limit)
{
    const size_t count = ldtm_spec_count();
    if (!slots || !count || count > limit || count > IFS_PARTITION_V2_LIMIT ||
        !ifs_partition_workspace_v2(sector) || capacity % sector) return -1;
    uint64_t end = 0;
    for (size_t i = 0; i < count; ++i) {
        const LdtmFilesystemSpec *spec = &ldtm_specs()[i];
        IfsPartitionV2 *slot = &slots[i];
        if (!spec->label || !*spec->label || strlen(spec->label) >= sizeof slot->name ||
            spec->creator == LDTM_CREATOR_MANUAL || (!spec->image_kib == !spec->size_mib)) return -1;
        *slot = (IfsPartitionV2){.bytes = ldtm_image_bytes(spec)};
        memcpy(slot->name, spec->label, strlen(spec->label) + 1u);
        LdtmPartitionCall call = {.spec=spec, .capacity=capacity, .sector=sector,
                                  .end=end, .slot=slot};
        if (partition_dispatch(&call) != IFS_FS_OK || !slot->offset ||
            slot->offset < end || slot->offset % sector || slot->bytes % sector ||
            slot->offset > capacity || slot->bytes > capacity - slot->offset ||
            slot->bytes != ldtm_image_bytes(spec) ||
            strncmp(slot->name, spec->label, sizeof slot->name)) {
            fprintf(stderr, "%s: cannot plan this partition on the selected disk\n", spec->key);
            return -1;
        }
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(slots[j].name, slot->name)) return -1;
        end = slot->offset + slot->bytes;
    }
    return 0;
}

int ldtm_partition_create(const IfsPartitionHostV2 *host, const IfsPartitionV2 *slots, size_t count)
{
    if (!host || !slots || !count || count != ldtm_spec_count() ||
        count > IFS_PARTITION_V2_LIMIT) return -1;
    for (size_t i = 0; i < count; ++i) {
        const LdtmFilesystemSpec *spec = &ldtm_specs()[i];
        if (slots[i].bytes != ldtm_image_bytes(spec) ||
            strncmp(slots[i].name, spec->label, sizeof slots[i].name)) return -1;
    }
    /* Dispatch exactly once. A failed write is never retried using another
     * provider, even if the backup was the only region touched. */
    LdtmPartitionCall call = {.spec=ldtm_specs(), .table=slots,
                              .count=(uint32_t)count, .host=host};
    return partition_dispatch(&call);
}

int ldtm_transport_is_field_media(int removable, const char *transport) {
    /*
     * Transport class is discovery metadata, not a destructive-write safety
     * authority. Test Media already requires a whole writable disk, rejects
     * active system storage, requires sufficient capacity and a stable
     * serial/WWN identity, and binds destructive Build to an exact typed
     * device confirmation plus SHA-256 fingerprint revalidation immediately
     * before repartitioning. A fixed or virtual secondary disk is therefore a
     * valid deliberate test target; RM/TRAN must not veto that explicit choice.
     *
     * The historical function name is retained because both the GTK selector
     * and privileged worker use this shared policy point. Its result now means
     * "transport does not disqualify this test-media target" rather than
     * "physically removable medium".
     */
    (void)removable;
    (void)transport;
    return 1;
}

int ldtm_canonicalize_device(const char *input, char *output, size_t output_capacity)
{
    return infiltratr_realpath_copy(input, output, output_capacity) ? 0 : -1;
}

const char *ldtm_creator_display_name(const LdtmFilesystemSpec *spec) {
    if (spec == NULL) return "Unavailable";
    return spec->creator == LDTM_CREATOR_MANUAL ?
        "Manual" : "Filesystem driver";
}

/* Only the canonical Common V2 provider capabilities grant Test Media
 * availability. Read-only proof of FORMAT and writable CORE methods occurs
 * before any image or physical medium can be altered. */
int ldtm_spec_creator_available(const LdtmFilesystemSpec *spec,
                                char *detail,size_t capacity)
{
    if(!spec || !detail || !capacity)return 0;
    if(spec->creator==LDTM_CREATOR_MANUAL) {
        (void)snprintf(detail,capacity,"Reserved: %s",spec->note);
        return 0;
    }
    char missing[384]={0};
    const int ready=ldtm_common_v2_media_detail(spec,missing,sizeof(missing));
    if(ready)
        (void)snprintf(detail,capacity,"%s: required Common V2 operations available",spec->key);
    else
        (void)snprintf(detail,capacity,"%s: missing %s; operation refused",spec->key,missing);
    return ready;
}

int ldtm_required_modules_available(char *detail, size_t detail_capacity) {
    if (!detail || detail_capacity == 0U) return 0;
    if(!ldtm_spec_count()){
        (void)snprintf(detail,detail_capacity,"No unique trusted Common V2 providers discovered; refusing operation");
        return 0;
    }
    /*
     * Never curate a secondary subset of filesystem types here: omitted
     * entries used to let Test Media erase/repartition a disk before finding
     * out FAT32, NTFS, XFS or UFS2 was unavailable. Every configured creator
     * must pass its own read-only module/ABI preflight.
     */
    for (size_t i = 0U; i < ldtm_spec_count(); ++i) {
        const LdtmFilesystemSpec *spec = &ldtm_specs()[i];
        if (!ldtm_spec_creator_available(spec, detail, detail_capacity))
            return 0;
    }
    return 1;
}

/* Bind the exact sorted provider layout to the GUI confirmation. A change
 * in installed format identities, capacities or namespace roles changes
 * this hash. It is not a claim about provider binary authenticity. */
int ldtm_catalogue_fingerprint(char output[65])
{
    if(!output)return -1;
    output[0]=0;
    if(!ldtm_spec_count())return -1;
    EVP_MD_CTX *ctx=EVP_MD_CTX_new();
    if(!ctx)return -1;
    int ok=EVP_DigestInit_ex(ctx,EVP_sha256(),NULL)==1;
    for(size_t i=0;ok&&i<ldtm_spec_count();i++){
        const LdtmFilesystemSpec *s=&ldtm_specs()[i];
        char row[256];
        int n=snprintf(row,sizeof row,"%s\t%s\t%u\t%u\t%u\t%u\n",
                       s->key,s->label,s->size_mib,s->payload_mib,(unsigned)s->creator,s->image_kib);
        ok=n>0&&(size_t)n<sizeof row&&EVP_DigestUpdate(ctx,row,(size_t)n)==1;
    }
    unsigned char hash[32];unsigned n=0;
    if(ok)ok=EVP_DigestFinal_ex(ctx,hash,&n)==1&&n==sizeof hash;
    EVP_MD_CTX_free(ctx);
    if(!ok)return -1;
    static const char hex[]="0123456789abcdef";
    for(unsigned i=0;i<sizeof hash;i++){
        output[2u*i]=hex[hash[i]>>4];output[2u*i+1u]=hex[hash[i]&15u];
    }
    output[64]=0;return 0;
}
