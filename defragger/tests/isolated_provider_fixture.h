/* SPDX-License-Identifier: GPL-3.0-or-later
 * Historical provider-only test trees have no OS library packages. Never
 * compile their directory walker into the application or stack tests. */
#ifndef LD_LEGACY_FIXTURE
#error "Only for isolated driver fixture builds"
#endif
/* Open the authority namespace once. Every path component must be owned
 * by root and not writable by group/others; symlink traversal is forbidden. */
static int ifs_open_module_directory(void) {
    const char *parent_path="/System";
#ifdef IFS_MODULE_TESTING
    const char *test_parent=getenv("IFS_TEST_MODULE_PARENT");
    if(test_parent && *test_parent) parent_path=test_parent;
#endif
    int parent = open(parent_path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (parent < 0 || !trusted(parent, 1)) {
        if (parent >= 0) close(parent);
        return -1;
    }
    int libraries = openat(parent, "Libraries", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    close(parent);
    if (libraries < 0 || !trusted(libraries, 1)) {
        if (libraries >= 0) close(libraries);
        return -1;
    }
    int directory = openat(libraries, "Filesystems",
                           O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    close(libraries);
    if (directory < 0 || !trusted(directory, 1)) {
        if (directory >= 0) close(directory);
        return -1;
    }
    return directory;
}

static int ifs_safe_module_filename(const char *name) {
    const size_t length = strlen(name);
    if (length < 4u || length > 59u ||
        strcmp(name + length - 3u, ".so") != 0)
        return 0;
    for (size_t n = 0u; n < length; ++n) {
        const unsigned char ch = (unsigned char)name[n];
        if (!((ch >= 'a' && ch <= 'z') ||
              (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') ||
              ch == '_' || ch == '-' || ch == '.' || ch == '+' || ch == ' '))
            return 0;
    }
    return 1;
}

/* Inspect metadata without opening or writing any filesystem target. Never
 * trust a filename as a format identity: that identity comes from the SO's
 * versioned interface. An incompatible module is not a generic provider. */
static int ifs_probe_module_v2(int directory, const char *name,
                               char format[IFS_FS_MAX_FORMAT_ID+1u], uint64_t *capabilities,
                               uint64_t *group_mask, uint64_t *media_caps,
                               IfsInventoryChoices *choices) {
    if (!ifs_safe_module_filename(name) || !format || !capabilities || !group_mask)
        return -1;
    int fd = openat(directory, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    if (!trusted(fd, 0)) { close(fd); return -1; }
    char path[64];
    if (snprintf(path, sizeof(path), "/proc/self/fd/%d", fd) >=
        (int)sizeof(path)) {
        close(fd);
        return -1;
    }
    void *image = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!image) { close(fd); return -1; }
    void *symbol = dlsym(image, IFS_FS_COMMON_EXPORT_V2);
    IfsFsModuleApiEntryV2 entry = NULL;
    _Static_assert(sizeof(entry) == sizeof(symbol), "dlsym pointer width");
    memcpy(&entry, &symbol, sizeof(entry));
    const IfsFsModuleApiV2 *api = entry ? entry() : NULL;
    int result = -1;
    if (api && ifs_fs_api_v2_valid(api, api->format_id) &&
        (api->runtime_profiles & IFS_FS_PROFILE_HOSTED)) {
        const IfsFsDefragOpsV2 *defrag =
            (const IfsFsDefragOpsV2 *)ifs_fs_group_v2(
                api, IFS_FS_GROUP_DEFRAG);
        const size_t length = strnlen(api->format_id, IFS_FS_MAX_FORMAT_ID+1u);
        if (length > 0u && length <= IFS_FS_MAX_FORMAT_ID) {
            const IfsFsVolumeMediaOpsV2 *media = ifs_fs_volume_media_v2(api);
            memcpy(format, api->format_id, length + 1u);
            *capabilities = defrag ? defrag->header.capabilities : 0u;
            *group_mask = api->group_mask;
            if (choices) inventory_choices(api,choices);
            if (media_caps) *media_caps = media ? media->media_capabilities : 0u;
            result = 0;
        }
    }
    dlclose(image);
    close(fd);
    return result;
}

static int fixture_visit(IfsFilesystemVisitorV2 visitor,void *context)
{
    if(!visitor)return -1;
    int directory=ifs_open_module_directory();
    if(directory<0)return -1;
    DIR *entries=fdopendir(directory);
    if(!entries){close(directory);return -1;}
    int rc=0;
    for(;;) {
        errno=0;
        struct dirent *item=readdir(entries);
        if(!item){if(errno)rc=-1;break;}
        char id[IFS_FS_MAX_FORMAT_ID+1u]={0};
        uint64_t caps=0u,groups=0u,media=0u;
        if(ifs_probe_module_v2(directory,item->d_name,id,&caps,&groups,&media,NULL))continue;
        rc=visitor(context,id,caps,groups,media);
        if(rc)break;
    }
    closedir(entries);
    return rc;
}

/* Read-only inventory includes all trusted hosted Common V2 providers, even
 * CORE/VOLUME-only modules. The mutation lookup still requires DEFRAG. */
static int fixture_list(void) {
    int directory = ifs_open_module_directory();
    if (directory < 0) {
        fputs("{\"schema\":1,\"authority_available\":false,\"modules\":[]}\n", stdout);
        return 0;
    }
    DIR *entries = fdopendir(directory);
    if (!entries) { close(directory); return 1; }
    int first = 1;
    fputs("{\"schema\":1,\"authority_available\":true,\"modules\":[", stdout);
    struct dirent *item;
    while ((item = readdir(entries)) != NULL) {
        char format[IFS_FS_MAX_FORMAT_ID+1u];
        uint64_t capabilities = 0u, groups = 0u;
        IfsInventoryChoices choices;
        if (ifs_probe_module_v2(directory, item->d_name,
                                format, &capabilities, &groups, NULL, &choices) != 0)
            continue;
        if (!first) fputc(',', stdout);
        first = 0;
        const int has_defrag =
            (groups & IFS_FS_GROUP_BIT(IFS_FS_GROUP_DEFRAG)) != 0u;
        printf("{\"format_id\":\"%s\",\"filename\":\"%s\","
               "\"abi\":2,\"group_mask\":%llu,\"capabilities\":%llu,"
               "\"defrag_group\":%s,\"format_choices\":",
               format, item->d_name, (unsigned long long)groups,
               (unsigned long long)capabilities,
               has_defrag ? "true" : "false");
        print_inventory_choices(&choices);
        printf(",\"separate_identity\":%s",choices.separate_identity ? "true" : "false");
        fputc('}',stdout);
    }
    fputs("]}\n", stdout);
    closedir(entries);
    return ferror(stdout) ? 1 : 0;
}

/* Resolve by the module's exported format_id, not a guessed name or a host
 * filesystem registry. Duplicate providers fail closed. The dispatcher then
 * loads the returned trusted SO again and revalidates its ABI and identity. */
static int fixture_find(
    const char *format, char *filename, size_t capacity, int require_defrag,
    uint64_t *actual_capabilities, uint64_t *media_capabilities) {
    if (!format || !filename || capacity == 0u) return -1;
    if(!ifs_fs_format_id_valid(format))return -1;
    int directory = ifs_open_module_directory();
    if (directory < 0) return -1;
    DIR *entries = fdopendir(directory);
    if (!entries) { close(directory); return -1; }
    char selected[64] = "";
    unsigned int matches = 0u;
    uint64_t selected_capabilities = 0u, selected_media = 0u;
    struct dirent *item;
    while ((item = readdir(entries)) != NULL) {
        char discovered[IFS_FS_MAX_FORMAT_ID+1u];
        uint64_t capabilities = 0u, groups = 0u, media = 0u;
        if (ifs_probe_module_v2(directory, item->d_name,
                                discovered, &capabilities, &groups,
                                &media,NULL) != 0 ||
            strcmp(discovered, format) != 0)
            continue;
        if (++matches != 1u) break;
        /* The trust/filename probe above already bounds names to 59
         * characters. Re-check here before copying because dirent names
         * are externally supplied and -Werror must not permit truncation. */
        const size_t name_length = strnlen(item->d_name, sizeof(selected));
        if (name_length == 0u || name_length >= sizeof(selected)) {
            matches = 2u;
            break;
        }
        memcpy(selected, item->d_name, name_length + 1u);
        selected_capabilities = capabilities;
        selected_media = media;
    }
    closedir(entries);
    const size_t selected_length = strlen(selected);
    /* Count every trusted provider, including CORE/VOLUME-only modules.
     * A second owner of the same format is ambiguous even if it lacks
     * DEFRAG. Filtering it out first would silently choose a writer. */
    if(matches>1u)return -2; /* duplicate descriptor ownership */
    if (matches != 1u || (require_defrag && !selected_capabilities) ||
        selected_length == 0u || selected_length + 1u > capacity)
        return -1;
    memcpy(filename, selected, selected_length + 1u);
    if(actual_capabilities)*actual_capabilities=selected_capabilities;
    if(media_capabilities)*media_capabilities=selected_media;
    return 0;
}
/* Resolve aliases without consulting labels or accepting multiple owners. */
static int fixture_detect(
    const char *target,const char *const *candidates,size_t count,
    char *format,size_t format_capacity,char *filename,size_t filename_capacity)
{
    char match_format[IFS_FS_MAX_FORMAT_ID+1u]={0},match_file[64]={0};
    unsigned matches=0u,eligible=0u;
    if(!target || !*target || !candidates || !count || !format ||
       !format_capacity || !filename || !filename_capacity)return -1;
    format[0]=filename[0]='\0';
    for(size_t i=0;i<count;++i) {
        char found[64]={0};
        if(!ifs_fs_format_id_valid(candidates[i]))return -1;
        const int lookup=ifs_filesystem_module_find_readonly_v2(candidates[i],found,sizeof(found));
        if(lookup==-2)return -2;
        if(lookup!=0)continue;
        char *argv[]={(char *)"defragmenter-v2-probe",(char *)"probe-only",(char *)target,NULL};
        ++eligible;
        const int vote=ifs_filesystem_module_run(candidates[i],found,3,argv);
        if(vote==IDENTITY_NEGATIVE)continue;
        if(vote!=0)return IFS_DETECT_INCOMPLETE;
        if(++matches!=1u)return -2;
        memcpy(match_format,candidates[i],strlen(candidates[i])+1u);
        memcpy(match_file,found,strlen(found)+1u);
    }
    if(!eligible)return IFS_DETECT_UNAVAILABLE;
    if(!matches)return IFS_DETECT_ABSENT;
    if(matches!=1u || strlen(match_file)+1u>filename_capacity ||
       strlen(match_format)+1u>format_capacity)return -1;
    memcpy(format,match_format,strlen(match_format)+1u);
    memcpy(filename,match_file,strlen(match_file)+1u);
    return 0;
}

/* No registry or name inference: every installed hosted descriptor may
 * identify the target. Duplicate identity and multiple matches fail closed.
 */
static int fixture_auto(const char *target,char *format,
    size_t format_capacity,char *filename,size_t filename_capacity)
{
    if(!target || !*target || !format || !format_capacity ||
       !filename || !filename_capacity)return -1;
    format[0]=filename[0]='\0';
    int directory=ifs_open_module_directory();
    if(directory<0)return -1;
    DIR *entries=fdopendir(directory);
    if(!entries){close(directory);return -1;}
    char chosen[IFS_FS_MAX_FORMAT_ID+1u]={0},file[64]={0};
    unsigned matches=0u,eligible=0u;
    int result=-1;
    for(;;) {
        errno=0;
        struct dirent *item=readdir(entries);
        if(!item){if(!errno)result=0;break;}
        char id[IFS_FS_MAX_FORMAT_ID+1u]={0};
        uint64_t caps=0u,groups=0u;
        if(ifs_probe_module_v2(directory,item->d_name,id,&caps,&groups,0,NULL))continue;
        char *argv[]={(char *)"defragmenter-v2-probe",(char *)"probe-only",
            (char *)target,NULL};
        ++eligible;
        const int vote=ifs_filesystem_module_run(id,item->d_name,3,argv);
        if(vote==IDENTITY_NEGATIVE)continue;
        if(vote){result=IFS_DETECT_INCOMPLETE;break;}
        if(++matches!=1u){result=-2;break;}
        memcpy(chosen,id,strlen(id)+1u);
        memcpy(file,item->d_name,strlen(item->d_name)+1u);
    }
    closedir(entries);
    if(result)return result;
    if(!eligible)return IFS_DETECT_UNAVAILABLE;
    if(!matches)return IFS_DETECT_ABSENT;
    if(matches!=1u || strlen(chosen)+1u>format_capacity ||
       strlen(file)+1u>filename_capacity)return -1;
    char unique[64];
    result=ifs_filesystem_module_find_readonly_v2(chosen,unique,sizeof(unique));
    if(result || strcmp(unique,file))return result==-2?-2:-1;
    memcpy(format,chosen,strlen(chosen)+1u);
    memcpy(filename,file,strlen(file)+1u);
    return 0;
}
