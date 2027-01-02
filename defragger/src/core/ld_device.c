// SPDX-License-Identifier: GPL-3.0-or-later
#include "ld_device.h"
#include "ld_runtime.h"
#include "../../native/system/library.h"
#include "../../native/system/expansion.h"
#include "../../native/system/dos_list.h"

#include "infiltratr/core.h"
#include "infiltratr/posix.h"
#include "infiltratr/posix_path.h"
#include "infiltratr/token.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <linux/fs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

enum { LD_MAX_RELATED_DEVICES = 1024 };

typedef struct {
    dev_t value;
    bool exact_mapping;
    bool relations_scanned;
    bool children_scanned;
} LdRelatedDevice;

static bool ld_add_related_device(LdRelatedDevice *devices, size_t *count,
                                  dev_t value, bool exact_mapping) {
    for (size_t index = 0; index < *count; ++index) {
        if (devices[index].value != value) continue;
        if (exact_mapping) devices[index].exact_mapping = true;
        return true;
    }
    if (*count >= LD_MAX_RELATED_DEVICES) {
        errno = EOVERFLOW;
        return false;
    }
    devices[*count] = (LdRelatedDevice){
        .value = value,
        .exact_mapping = exact_mapping,
        .relations_scanned = false,
        .children_scanned = false,
    };
    (*count)++;
    return true;
}

static bool ld_parse_device_number(const char *text, dev_t *result) {
    if (text == NULL || result == NULL) return false;
    const char *cursor = text;
    uint64_t found_major = 0U;
    uint64_t found_minor = 0U;
    if (!infiltratr_parse_u64_token(&cursor, 10U, &found_major) ||
        found_major > UINT_MAX || *cursor != ':')
        return false;
    cursor++;
    if (!infiltratr_parse_u64_token(&cursor, 10U, &found_minor) ||
        found_minor > UINT_MAX || *cursor != '\0')
        return false;
    *result = makedev((unsigned)found_major, (unsigned)found_minor);
    return true;
}

static bool ld_read_sysfs_device(const char *path, dev_t *result) {
    char text[64];
    if (!infiltratr_read_text_file(path, text, sizeof(text))) return false;
    if (!ld_parse_device_number(text, result)) {
        errno = EIO;
        return false;
    }
    return true;
}

static bool ld_resolve_sysfs_device(dev_t device, char *path, size_t size) {
    char link_path[PATH_MAX];
    int length = snprintf(link_path, sizeof(link_path), "/sys/dev/block/%u:%u",
                          major(device), minor(device));
    if (length < 0) {
        errno = EIO;
        return false;
    }
    if ((size_t)length >= sizeof(link_path)) {
        errno = ENAMETOOLONG;
        return false;
    }
    return infiltratr_realpath_copy(link_path, path, size);
}

static bool ld_sysfs_is_partition(const char *sysfs_path, bool *is_partition) {
    if (sysfs_path == NULL || is_partition == NULL) {
        errno = EINVAL;
        return false;
    }
    char path[PATH_MAX];
    const int length = snprintf(path, sizeof(path), "%s/partition", sysfs_path);
    if (length < 0) {
        errno = EIO;
        return false;
    }
    if ((size_t)length >= sizeof(path)) {
        errno = ENAMETOOLONG;
        return false;
    }

    struct stat status;
    if (stat(path, &status) == 0) {
        *is_partition = true;
        return true;
    }
    if (errno == ENOENT) {
        *is_partition = false;
        return true;
    }
    return false;
}

static bool ld_collect_sysfs_directory(const char *path,
                                       LdRelatedDevice *devices,
                                       size_t *count, bool exact_mapping,
                                       bool require_device_entries) {
    DIR *directory = opendir(path);
    if (directory == NULL) return false;

    int failure = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(directory);
        if (entry == NULL) {
            if (errno != 0) failure = errno;
            break;
        }
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;

        char device_path[PATH_MAX];
        const int length = snprintf(device_path, sizeof(device_path), "%s/%s/dev",
                                    path, entry->d_name);
        if (length < 0) {
            failure = EIO;
            break;
        }
        if ((size_t)length >= sizeof(device_path)) {
            failure = ENAMETOOLONG;
            break;
        }

        dev_t related = 0;
        if (!ld_read_sysfs_device(device_path, &related)) {
            if (require_device_entries) {
                failure = errno == 0 ? EIO : errno;
                break;
            }
            continue;
        }
        if (!ld_add_related_device(devices, count, related, exact_mapping)) {
            failure = errno == 0 ? EOVERFLOW : errno;
            break;
        }
    }

    (void)closedir(directory);
    if (failure != 0) {
        errno = failure;
        return false;
    }
    return true;
}

static bool ld_add_partition_parent_device(const char *sysfs_path,
                                           bool is_partition,
                                           LdRelatedDevice *devices,
                                           size_t *count) {
    if (!is_partition) return true;

    char parent_path[PATH_MAX];
    int length = snprintf(parent_path, sizeof(parent_path), "%s", sysfs_path);
    if (length < 0) {
        errno = EIO;
        return false;
    }
    if ((size_t)length >= sizeof(parent_path)) {
        errno = ENAMETOOLONG;
        return false;
    }
    char *separator = strrchr(parent_path, '/');
    if (separator == NULL) {
        errno = EIO;
        return false;
    }
    *separator = '\0';
    const size_t used = strlen(parent_path);
    if (used + sizeof("/dev") > sizeof(parent_path)) {
        errno = ENAMETOOLONG;
        return false;
    }
    memcpy(parent_path + used, "/dev", sizeof("/dev"));

    /*
     * A partition's containing disk overlaps the selected range and therefore
     * belongs in the mount/swap safety set. Once sysfs has identified the node
     * as a partition, failure to read that parent's device number is not an
     * optional metadata miss: treating it as "no parent" could hide a mounted
     * whole-disk relation, so the topology walk must fail closed.
     */
    dev_t parent = 0;
    if (!ld_read_sysfs_device(parent_path, &parent)) return false;
    return ld_add_related_device(devices, count, parent, false);
}

static bool ld_collect_related_devices(dev_t target,
                                       LdRelatedDevice *devices,
                                       size_t *count) {
    /*
     * exact_mapping=true means this node itself maps the selected storage
     * range. Child partitions of such a whole-device mapping overlap it and
     * must be checked. A parent device that merely contains the selected
     * partition is exact_mapping=false: the parent itself overlaps the target,
     * but its sibling partitions do not.
     *
     * Linux's block sysfs ABI is asymmetric here. Whole disks and stacked
     * devices expose both holders/ and slaves/ relation directories; partition
     * kobjects expose holders/ but do not own a slaves/ directory. Requiring
     * slaves/ for a partition turns a valid ordinary partition into ENOENT and
     * prevents even read-only analysis. Detect the partition attribute first,
     * add its containing disk explicitly, and scan only relation directories
     * that exist by contract. Unexpected failures on required directories stay
     * fail-closed.
     */
    if (!ld_add_related_device(devices, count, target, true)) return false;

    for (size_t index = 0; index < *count; ++index) {
        char sysfs_path[PATH_MAX];
        if (!ld_resolve_sysfs_device(devices[index].value,
                                     sysfs_path, sizeof(sysfs_path)))
            return false;

        bool is_partition = false;
        if (!ld_sysfs_is_partition(sysfs_path, &is_partition)) return false;

        if (!devices[index].relations_scanned) {
            devices[index].relations_scanned = true;
            if (!ld_add_partition_parent_device(
                    sysfs_path, is_partition, devices, count))
                return false;

            char relation_path[PATH_MAX];
            const size_t relation_count = is_partition ? 1U : 2U;
            for (size_t relation = 0; relation < relation_count; ++relation) {
                const char *name = relation == 0 ? "holders" : "slaves";
                const int length = snprintf(
                    relation_path, sizeof(relation_path), "%s/%s",
                    sysfs_path, name);
                if (length < 0) {
                    errno = EIO;
                    return false;
                }
                if ((size_t)length >= sizeof(relation_path)) {
                    errno = ENAMETOOLONG;
                    return false;
                }
                if (!ld_collect_sysfs_directory(relation_path, devices, count,
                                                true, true))
                    return false;
            }
        }

        if (devices[index].exact_mapping && !is_partition &&
            !devices[index].children_scanned) {
            devices[index].children_scanned = true;
            if (!ld_collect_sysfs_directory(sysfs_path, devices, count,
                                            true, false))
                return false;
        }
    }
    return true;
}

static bool ld_related_contains(const LdRelatedDevice *devices,
                                size_t count, dev_t value) {
    for (size_t index = 0U; index < count; ++index)
        if (devices[index].value == value) return true;
    return false;
}

static bool ld_mount_target_is_user_media(const char *target) {
    return target != NULL &&
           (strcmp(target, "/mnt") == 0 ||
            infiltratr_string_starts_with(target, "/mnt/") ||
            infiltratr_string_starts_with(target, "/media/") ||
            infiltratr_string_starts_with(target, "/run/media/"));
}

static void ld_decode_mount_field(char *value);

bool ld_device_number_is_mounted(dev_t device_number) {
    LdRelatedDevice related[LD_MAX_RELATED_DEVICES];
    size_t related_count = 0;
    if (!ld_collect_related_devices(device_number, related, &related_count))
        ld_die_errno("validate block-device topology");

    FILE *file = fopen("/proc/self/mountinfo", "r");
    if (file == NULL) ld_die_errno("open /proc/self/mountinfo");
    char *line = NULL;
    size_t capacity = 0;
    bool mounted = false;
    while (getline(&line, &capacity, file) >= 0) {
        char *cursor = line;
        int field = 0;
        while (*cursor != '\0') {
            while (*cursor == ' ') cursor++;
            if (*cursor == '\0') break;
            field++;
            char *end = strchr(cursor, ' ');
            if (field == 3) {
                const char saved = end == NULL ? '\0' : *end;
                if (end != NULL) *end = '\0';
                dev_t found = 0;
                const bool valid = ld_parse_device_number(cursor, &found);
                if (end != NULL) *end = saved;
                if (valid) {
                    for (size_t index = 0; index < related_count; ++index) {
                        if (related[index].value == found) {
                            mounted = true;
                            break;
                        }
                    }
                    if (mounted) break;
                }
            }
            if (end == NULL) break;
            cursor = end + 1;
        }
        if (mounted) break;
    }
    free(line);
    fclose(file);
    if (mounted) return true;

    /*
     * Active swap is just as authoritative as a mount for raw-write safety.
     * Check both block-device swap and swapfiles hosted on any related device
     * so every filesystem worker using ld_path_is_mounted() inherits the same
     * fail-closed protection.
     */
    FILE *swaps = fopen("/proc/swaps", "r");
    if (swaps == NULL) ld_die_errno("open /proc/swaps");
    char swap_line[PATH_MAX + 256U];
    if (fgets(swap_line, sizeof(swap_line), swaps) == NULL) {
        const int failure = ferror(swaps) && errno != 0 ? errno : EIO;
        fclose(swaps);
        errno = failure;
        ld_die_errno("read /proc/swaps");
    }
    while (fgets(swap_line, sizeof(swap_line), swaps) != NULL) {
        char source[PATH_MAX];
        if (sscanf(swap_line, "%4095s", source) != 1) continue;
        ld_decode_mount_field(source);
        struct stat swap_status;
        if (stat(source, &swap_status) != 0) {
            const int failure = errno;
            fclose(swaps);
            errno = failure;
            ld_die_errno("stat active swap");
        }
        const dev_t found = S_ISBLK(swap_status.st_mode)
            ? swap_status.st_rdev : swap_status.st_dev;
        if (ld_related_contains(related, related_count, found)) {
            fclose(swaps);
            return true;
        }
    }
    if (ferror(swaps)) {
        const int failure = errno == 0 ? EIO : errno;
        fclose(swaps);
        errno = failure;
        ld_die_errno("read /proc/swaps");
    }
    fclose(swaps);
    return false;
}

static bool ld_sysfs_text(const char *sysfs, const char *suffix,
                          char *output, size_t output_size) {
    char path[PATH_MAX];
    const int length = snprintf(path, sizeof(path), "%s/%s", sysfs, suffix);
    if (length < 0 || (size_t)length >= sizeof(path)) return false;
    return infiltratr_read_text_file(path, output, output_size);
}

static bool ld_sysfs_size_bytes(const char *sysfs, uint64_t *size_bytes) {
    char path[PATH_MAX];
    uint64_t sectors = 0U;
    if (sysfs == NULL || size_bytes == NULL) return false;
    const int length = snprintf(path, sizeof(path), "%s/size", sysfs);
    if (length < 0 || (size_t)length >= sizeof(path) ||
        !infiltratr_read_u64_file(path, &sectors) ||
        sectors > UINT64_MAX / UINT64_C(512))
        return false;
    *size_bytes = sectors * UINT64_C(512);
    return true;
}

static void ld_read_udev_properties(dev_t device, LdBlockDeviceInfo *info) {
    char path[PATH_MAX];
    const int length = snprintf(path, sizeof(path), "/run/udev/data/b%u:%u",
                                major(device), minor(device));
    if (length < 0 || (size_t)length >= sizeof(path)) return;

    FILE *file = fopen(path, "r");
    if (file == NULL) return;
    char *line = NULL;
    size_t capacity = 0U;
    while (getline(&line, &capacity, file) >= 0) {
        infiltratr_trim_line_end(line);
        const char *value = NULL;
        if (infiltratr_string_starts_with(line, "E:ID_SERIAL_SHORT="))
            value = line + strlen("E:ID_SERIAL_SHORT=");
        else if (info->serial[0] == '\0' &&
                 infiltratr_string_starts_with(line, "E:ID_SERIAL="))
            value = line + strlen("E:ID_SERIAL=");
        else if (infiltratr_string_starts_with(line, "E:ID_WWN="))
            value = line + strlen("E:ID_WWN=");
        else if (infiltratr_string_starts_with(line, "E:ID_BUS="))
            value = line + strlen("E:ID_BUS=");
        else
            continue;

        if (infiltratr_string_starts_with(line, "E:ID_WWN=")) {
            if (info->wwn[0] == '\0')
                infiltratr_copy_string(info->wwn, sizeof(info->wwn), value);
        } else if (infiltratr_string_starts_with(line, "E:ID_BUS=")) {
            if (info->transport[0] == '\0')
                infiltratr_copy_string(info->transport, sizeof(info->transport), value);
        } else if (info->serial[0] == '\0') {
            infiltratr_copy_string(info->serial, sizeof(info->serial), value);
        }
    }
    free(line);
    (void)fclose(file);
}

int ld_block_device_info(const char *path, LdBlockDeviceInfo *info) {
    if (path == NULL || info == NULL) {
        errno = EINVAL;
        return -1;
    }
    memset(info, 0, sizeof(*info));

    struct stat st;
    if (stat(path, &st) != 0)
        return -1;
    if (!S_ISBLK(st.st_mode)) {
        errno = ENOTBLK;
        return -1;
    }

    char sysfs[PATH_MAX];
    if (!ld_resolve_sysfs_device(st.st_rdev, sysfs, sizeof(sysfs))) {
        errno = ENODEV;
        return -1;
    }

    char partition_path[PATH_MAX];
    int length = snprintf(partition_path, sizeof(partition_path),
                          "%s/partition", sysfs);
    if (length < 0 || (size_t)length >= sizeof(partition_path)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    if (access(partition_path, F_OK) == 0) {
        info->whole_disk = false;
    } else if (errno == ENOENT) {
        info->whole_disk = true;
    } else {
        return -1;
    }

    /*
     * Linux exposes block-device capacity in /sys as a count of 512-byte
     * sectors. Prefer that metadata path so callers that only need identity
     * information do not require permission to open the raw device node.
     * The privileged writer still reopens/revalidates the target before any
     * destructive operation. Fall back to BLKGETSIZE64 for unusual kernels.
     */
    if (!ld_sysfs_size_bytes(sysfs, &info->size_bytes)) {
        int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
        if (fd < 0) return -1;
        const int size_result = ld_fd_size_bytes(fd, &info->size_bytes);
        const int size_error = errno;
        (void)close(fd);
        if (size_result != 0) {
            errno = size_error;
            return -1;
        }
    }

    char numeric_path[PATH_MAX];
    uint64_t value = 0U;
    length = snprintf(numeric_path, sizeof(numeric_path), "%s/removable", sysfs);
    if (length < 0 || (size_t)length >= sizeof(numeric_path) ||
        !infiltratr_read_u64_file(numeric_path, &value) || value > 1U) {
        errno = EIO;
        return -1;
    }
    info->removable = value != 0U;

    value = 0U;
    length = snprintf(numeric_path, sizeof(numeric_path), "%s/ro", sysfs);
    if (length < 0 || (size_t)length >= sizeof(numeric_path) ||
        !infiltratr_read_u64_file(numeric_path, &value) || value > 1U) {
        errno = EIO;
        return -1;
    }
    info->read_only = value != 0U;

    if (!ld_sysfs_text(sysfs, "device/model", info->model, sizeof(info->model)))
        (void)ld_sysfs_text(sysfs, "device/name", info->model, sizeof(info->model));
    (void)ld_sysfs_text(sysfs, "device/serial", info->serial, sizeof(info->serial));
    if (!ld_sysfs_text(sysfs, "device/wwid", info->wwn, sizeof(info->wwn)))
        (void)ld_sysfs_text(sysfs, "wwid", info->wwn, sizeof(info->wwn));

    /*
     * MMC/SD exposes the card CID directly in sysfs. Some controllers do not
     * synthesise ID_SERIAL/WWN udev properties even though the medium has a
     * stable hardware identity. Preserve that identity as a namespaced WWN
     * fallback rather than treating the card as anonymous.
     */
    if (info->serial[0] == '\0' && info->wwn[0] == '\0') {
        char cid[96] = "";
        const char *base = infiltratr_path_basename(path);
        if (base != NULL && infiltratr_string_starts_with(base, "mmcblk") &&
            ld_sysfs_text(sysfs, "device/cid", cid, sizeof(cid)) &&
            cid[0] != '\0') {
            (void)snprintf(info->wwn, sizeof(info->wwn), "mmc-cid:%s", cid);
        }
    }

    ld_read_udev_properties(st.st_rdev, info);

    if (info->transport[0] == '\0') {
        const char *base = infiltratr_path_basename(path);
        const char *transport = "";
        if (strstr(sysfs, "/usb") != NULL) transport = "usb";
        else if (base != NULL && infiltratr_string_starts_with(base, "nvme"))
            transport = "nvme";
        else if (base != NULL && infiltratr_string_starts_with(base, "mmcblk"))
            transport = "mmc";
        else if (strstr(sysfs, "/ata") != NULL) transport = "sata";
        else if (strstr(sysfs, "/virtio") != NULL) transport = "virtio";
        else if (strstr(sysfs, "/scsi") != NULL) transport = "scsi";
        infiltratr_copy_string(info->transport, sizeof(info->transport), transport);
    }
    return 0;
}

int ld_block_device_has_system_use(const char *path, bool *in_use) {
    if (path == NULL || in_use == NULL) {
        errno = EINVAL;
        return -1;
    }
    *in_use = true;

    struct stat target;
    if (stat(path, &target) != 0)
        return -1;
    if (!S_ISBLK(target.st_mode)) {
        errno = ENOTBLK;
        return -1;
    }

    LdRelatedDevice related[LD_MAX_RELATED_DEVICES];
    size_t related_count = 0U;
    if (!ld_collect_related_devices(target.st_rdev, related, &related_count)) {
        if (errno == 0) errno = EIO;
        return -1;
    }

    FILE *mounts = fopen("/proc/self/mountinfo", "r");
    if (mounts == NULL) return -1;
    char *line = NULL;
    size_t capacity = 0U;
    while (getline(&line, &capacity, mounts) >= 0) {
        char device_text[64] = "";
        char mountpoint[PATH_MAX] = "";
        if (sscanf(line, "%*s %*s %63s %*s %4095s",
                   device_text, mountpoint) != 2)
            continue;
        dev_t mounted_device = 0;
        if (ld_parse_device_number(device_text, &mounted_device) &&
            ld_related_contains(related, related_count, mounted_device) &&
            !ld_mount_target_is_user_media(mountpoint)) {
            free(line);
            fclose(mounts);
            *in_use = true;
            return 0;
        }
    }
    free(line);
    if (ferror(mounts)) {
        const int failure = errno == 0 ? EIO : errno;
        fclose(mounts);
        errno = failure;
        return -1;
    }
    fclose(mounts);

    FILE *swaps = fopen("/proc/swaps", "r");
    if (swaps == NULL) return -1;
    char swap_line[PATH_MAX + 256U];
    if (fgets(swap_line, sizeof(swap_line), swaps) == NULL) {
        fclose(swaps);
        errno = EIO;
        return -1;
    }
    while (fgets(swap_line, sizeof(swap_line), swaps) != NULL) {
        char source[PATH_MAX];
        if (sscanf(swap_line, "%4095s", source) != 1) continue;
        struct stat swap_stat;
        if (stat(source, &swap_stat) != 0) {
            fclose(swaps);
            return -1;
        }
        const dev_t device = S_ISBLK(swap_stat.st_mode)
            ? swap_stat.st_rdev : swap_stat.st_dev;
        if (ld_related_contains(related, related_count, device)) {
            fclose(swaps);
            *in_use = true;
            return 0;
        }
    }
    if (ferror(swaps)) {
        const int failure = errno == 0 ? EIO : errno;
        fclose(swaps);
        errno = failure;
        return -1;
    }
    fclose(swaps);
    *in_use = false;
    return 0;
}

static void ld_decode_mount_field(char *value) {
    if (value == NULL) return;
    char *read_cursor = value;
    char *write_cursor = value;
    while (*read_cursor != '\0') {
        if (read_cursor[0] == '\\' &&
            read_cursor[1] != '\0' && read_cursor[2] != '\0' &&
            read_cursor[3] != '\0' &&
            read_cursor[1] >= '0' && read_cursor[1] <= '7' &&
            read_cursor[2] >= '0' && read_cursor[2] <= '7' &&
            read_cursor[3] >= '0' && read_cursor[3] <= '7') {
            const unsigned decoded =
                (unsigned)(read_cursor[1] - '0') * 64U +
                (unsigned)(read_cursor[2] - '0') * 8U +
                (unsigned)(read_cursor[3] - '0');
            *write_cursor++ = (char)decoded;
            read_cursor += 4;
        } else {
            *write_cursor++ = *read_cursor++;
        }
    }
    *write_cursor = '\0';
}

static bool ld_same_regular_object(const struct stat *left,
                                        const struct stat *right) {
    return left != NULL && right != NULL &&
           S_ISREG(left->st_mode) && S_ISREG(right->st_mode) &&
           left->st_dev == right->st_dev &&
           left->st_ino == right->st_ino;
}

static bool ld_mount_source_matches_regular_identity(
    const struct stat *target) {
    FILE *file = fopen("/proc/self/mountinfo", "r");
    if (file == NULL) ld_die_errno("open /proc/self/mountinfo");

    char *line = NULL;
    size_t capacity = 0U;
    bool mounted = false;
    while (getline(&line, &capacity, file) >= 0) {
        char *separator = strstr(line, " - ");
        if (separator == NULL) continue;
        char *cursor = separator + 3;
        char *filesystem_end = strchr(cursor, ' ');
        if (filesystem_end == NULL) continue;
        cursor = filesystem_end + 1;
        char *source_end = strchr(cursor, ' ');
        if (source_end == NULL) continue;
        *source_end = '\0';
        ld_decode_mount_field(cursor);

        struct stat source;
        mounted = stat(cursor, &source) == 0 &&
                  ld_same_regular_object(&source, target);
        *source_end = ' ';
        if (mounted) break;
    }
    free(line);
    fclose(file);
    return mounted;
}

static bool ld_loop_backing_file_matches_identity(
    const char *sysfs_path, const struct stat *target) {
    char backing_path[PATH_MAX];
    int length = snprintf(backing_path, sizeof(backing_path),
                          "%s/loop/backing_file", sysfs_path);
    if (length < 0 || (size_t)length >= sizeof(backing_path)) return false;

    char raw[PATH_MAX];
    if (!infiltratr_read_text_file(backing_path, raw, sizeof(raw))) return false;
    size_t raw_length = strlen(raw);
    while (raw_length > 0U &&
           (raw[raw_length - 1U] == '\n' || raw[raw_length - 1U] == '\r')) {
        raw[--raw_length] = '\0';
    }
    if (raw_length == 0U) return false;

    char candidate[PATH_MAX];
    if (raw[0] == '/') {
        length = snprintf(candidate, sizeof(candidate), "%s", raw);
    } else {
        length = snprintf(candidate, sizeof(candidate), "/%s", raw);
    }
    if (length < 0 || (size_t)length >= sizeof(candidate)) return false;

    struct stat backing;
    return stat(candidate, &backing) == 0 &&
           ld_same_regular_object(&backing, target);
}

static bool ld_regular_file_has_loop_mapping(
    const struct stat *target, bool require_mounted) {
    DIR *directory = opendir("/sys/dev/block");
    if (directory == NULL) return false;

    bool conflict = false;
    struct dirent *entry = NULL;
    while ((entry = readdir(directory)) != NULL) {
        if (entry->d_name[0] == '.') continue;
        dev_t device = 0;
        if (!ld_parse_device_number(entry->d_name, &device)) continue;

        char sysfs_path[PATH_MAX];
        if (!ld_resolve_sysfs_device(device, sysfs_path, sizeof(sysfs_path)))
            continue;
        if (!ld_loop_backing_file_matches_identity(sysfs_path, target))
            continue;
        if (!require_mounted || ld_device_number_is_mounted(device)) {
            conflict = true;
            break;
        }
    }
    closedir(directory);
    return conflict;
}

static bool ld_regular_file_is_active_swap(const struct stat *target) {
    FILE *swaps = fopen("/proc/swaps", "r");
    if (swaps == NULL) ld_die_errno("open /proc/swaps");

    char swap_line[PATH_MAX + 256U];
    if (fgets(swap_line, sizeof(swap_line), swaps) == NULL) {
        const int failure = ferror(swaps) && errno != 0 ? errno : EIO;
        fclose(swaps);
        errno = failure;
        ld_die_errno("read /proc/swaps");
    }

    bool active = false;
    while (fgets(swap_line, sizeof(swap_line), swaps) != NULL) {
        char source_path[PATH_MAX];
        if (sscanf(swap_line, "%4095s", source_path) != 1) continue;
        ld_decode_mount_field(source_path);
        struct stat source;
        if (stat(source_path, &source) != 0) {
            const int failure = errno;
            fclose(swaps);
            errno = failure;
            ld_die_errno("stat active swap");
        }
        if (ld_same_regular_object(&source, target)) {
            active = true;
            break;
        }
    }
    if (ferror(swaps)) {
        const int failure = errno == 0 ? EIO : errno;
        fclose(swaps);
        errno = failure;
        ld_die_errno("read /proc/swaps");
    }
    fclose(swaps);
    return active;
}

static bool ld_regular_file_is_mounted_identity(const struct stat *target) {
    return ld_mount_source_matches_regular_identity(target) ||
           ld_regular_file_has_loop_mapping(target, true) ||
           ld_regular_file_is_active_swap(target);
}

static bool ld_regular_file_write_conflict_identity(
    const struct stat *target) {
    /*
     * A writable image is unsafe not only while mounted, but while any loop
     * device still references the same inode. The loop may be mounted between
     * an earlier path check and the authoritative writable open.
     */
    return ld_mount_source_matches_regular_identity(target) ||
           ld_regular_file_has_loop_mapping(target, false) ||
           ld_regular_file_is_active_swap(target);
}

bool ld_path_is_mounted(const char *path) {
    if (path == NULL) {
        errno = EINVAL;
        ld_die_errno("stat device");
    }

    char *resolved = realpath(path, NULL);
    if (resolved == NULL) ld_die_errno("realpath target");

    struct stat status;
    if (stat(resolved, &status) != 0) {
        const int failure = errno;
        free(resolved);
        errno = failure;
        ld_die_errno("stat device");
    }

    bool mounted = false;
    if (S_ISBLK(status.st_mode)) {
        mounted = ld_device_number_is_mounted(status.st_rdev);
    } else if (S_ISREG(status.st_mode)) {
        mounted = ld_regular_file_is_mounted_identity(&status);
    }

    free(resolved);
    return mounted;
}

/*
 * The validation is intentionally repeated across the open boundary.
 *
 * A pathname is not a stable authority: another process can replace a regular
 * image or change block-device mount state after preflight. Therefore this
 * routine resolves and stats the candidate, rejects mounted/in-use writable
 * block devices and regular images, opens with no-follow/exclusive semantics
 * where applicable, compares fstat() identity with the pre-open object, then
 * repeats the mounted/in-use check against the opened object's stable identity.
 * Filesystem writers add their
 * UUID/serial/geometry checks on top of this generic object binding.
 */
int ld_device_try_open(const char *path, bool writable, LdDevice *device) {
    if (path == NULL || device == NULL) {
        errno = EINVAL;
        return -1;
    }
    memset(device, 0, sizeof(*device));
    device->fd = -1;

    char *resolved = realpath(path, NULL);
    if (resolved == NULL) return -1;

    struct stat expected;
    if (stat(resolved, &expected) != 0) {
        const int failure = errno;
        free(resolved);
        errno = failure;
        return -1;
    }
    const bool block = S_ISBLK(expected.st_mode);
    const bool regular = S_ISREG(expected.st_mode);
    if (!block && !regular) {
        free(resolved);
        errno = EINVAL;
        return -1;
    }
    if (writable &&
        ((block && ld_device_number_is_mounted(expected.st_rdev)) ||
         (regular && ld_regular_file_write_conflict_identity(&expected)))) {
        free(resolved);
        errno = EBUSY;
        return -1;
    }

    int flags = (writable ? O_RDWR : O_RDONLY) | O_CLOEXEC;
    if (block && writable) flags |= O_EXCL;
#ifdef O_NOFOLLOW
    flags |= O_NOFOLLOW;
#endif
    const int fd = open(resolved, flags);
    if (fd < 0) {
        const int failure = errno;
        free(resolved);
        errno = failure;
        return -1;
    }

    struct stat opened;
    if (fstat(fd, &opened) != 0) {
        const int failure = errno;
        (void)close(fd);
        free(resolved);
        errno = failure;
        return -1;
    }
    const bool same_kind =
        (expected.st_mode & S_IFMT) == (opened.st_mode & S_IFMT);
    const bool same_object =
        same_kind && expected.st_dev == opened.st_dev &&
        expected.st_ino == opened.st_ino &&
        (!block || expected.st_rdev == opened.st_rdev);
    if (!same_object) {
        (void)close(fd);
        free(resolved);
        errno = ESTALE;
        return -1;
    }
    if (writable &&
        ((block && ld_device_number_is_mounted(opened.st_rdev)) ||
         (regular && ld_regular_file_write_conflict_identity(&opened)))) {
        (void)close(fd);
        free(resolved);
        errno = EBUSY;
        return -1;
    }

    uint64_t size = 0;
    if (ld_fd_size_bytes(fd, &size) != 0) {
        const int failure = errno;
        (void)close(fd);
        free(resolved);
        errno = failure;
        return -1;
    }

    *device = (LdDevice){
        .fd = fd,
        .path = resolved,
        .writable = writable,
        .is_block = block,
        .size_bytes = size,
        .device_number = block ? opened.st_rdev : 0,
        .host_device = opened.st_dev,
        .inode = opened.st_ino,
    };
    return 0;
}

int ld_fd_size_bytes(int fd, uint64_t *size_bytes) {
    if (fd < 0 || size_bytes == NULL) {
        errno = EINVAL;
        return -1;
    }
    struct stat status;
    if (fstat(fd, &status) != 0) return -1;
    if (S_ISREG(status.st_mode)) {
        if (status.st_size < 0) {
            errno = EOVERFLOW;
            return -1;
        }
        *size_bytes = (uint64_t)status.st_size;
        return 0;
    }
    if (!S_ISBLK(status.st_mode)) {
        errno = EINVAL;
        return -1;
    }
    return ioctl(fd, BLKGETSIZE64, size_bytes);
}

/* MMC partitions have no device/cid of their own: the CID belongs to the
 * parent mmcblkN disk. Resolve the card sysfs node from the already-verified
 * partition number, never from a pathname supplied by a filesystem module. */
static bool ld_mmc_cid_from_sysfs(const char *sysfs, char *cid, size_t capacity)
{
    if (!sysfs || !cid || capacity < 33u) return false;
    cid[0] = '\0';
    char card[PATH_MAX];
    const int length = snprintf(card, sizeof(card), "%s", sysfs);
    if (length < 0 || (size_t)length >= sizeof(card)) return false;
    bool partition = false;
    if (!ld_sysfs_is_partition(card, &partition)) return false;
    if (partition) {
        char *slash = strrchr(card, '/');
        if (!slash || slash == card) return false;
        *slash = '\0';
    }
    const char *leaf = strrchr(card, '/');
    if (!leaf || !infiltratr_string_starts_with(leaf + 1, "mmcblk"))
        return false;
    /* A CID is the 128-bit physical card identifier, not a label/UUID that
     * formatting the filesystem or GPT can change. Reject missing or
     * malformed attributes rather than downgrading an active CID binding. */
    if (!ld_sysfs_text(card, "device/cid", cid, capacity)) return false;
    /* sysfs attributes end in a linefeed; preserve only the 32 CID digits. */
    size_t cid_length = strcspn(cid, "\r\n");
    cid[cid_length] = '\0';
    if (cid_length != 32u) return false;
    for (size_t i = 0; i < 32u; ++i) {
        const unsigned char c = (unsigned char)cid[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
              (c >= 'A' && c <= 'F')))
            return false;
    }
    return true;
}

/* Fast fail-closed revalidation for captured MMC CID identities: only
 * bounded sysfs reads of the card CID, partition start and partition size.
 * No /run/udev scan, no full /dev/disk directory enumeration. */
static bool ld_mmc_identity_from_sysfs(const char *sysfs,
                                      char *buffer, size_t capacity)
{
    char cid[96], start_path[PATH_MAX];
    uint64_t start = 0u, size_bytes = 0u;
    if (!ld_mmc_cid_from_sysfs(sysfs, cid, sizeof(cid)) ||
        !ld_sysfs_size_bytes(sysfs, &size_bytes))
        return false;
    const int n = snprintf(start_path, sizeof(start_path), "%s/start", sysfs);
    if (n < 0 || (size_t)n >= sizeof(start_path))
        return false;
    /* Keep the original identity grammar: start defaults to zero for disks
     * which have no partition-start attribute. */
    (void)infiltratr_read_u64_file(start_path, &start);
    const int written = snprintf(buffer, capacity,
        "block-hw:mmc-cid:%s||%" PRIu64 "|%" PRIu64,
        cid, start, size_bytes);
    return written >= 0 && (size_t)written < capacity;
}

static bool ld_stable_block_hardware_identity(
    dev_t device_number, char *buffer, size_t buffer_size)
{
    if (buffer == NULL || buffer_size == 0U) return false;
    buffer[0] = '\0';

    char sysfs[PATH_MAX];
    if (!ld_resolve_sysfs_device(device_number, sysfs, sizeof(sysfs)))
        return false;

    LdBlockDeviceInfo info;
    memset(&info, 0, sizeof(info));
    (void)ld_sysfs_text(sysfs, "device/serial",
                        info.serial, sizeof(info.serial));
    if (!ld_sysfs_text(sysfs, "device/wwid",
                       info.wwn, sizeof(info.wwn)))
        (void)ld_sysfs_text(sysfs, "wwid",
                            info.wwn, sizeof(info.wwn));
    ld_read_udev_properties(device_number, &info);
    if (info.serial[0] == '\0' && info.wwn[0] == '\0')
        return ld_mmc_identity_from_sysfs(sysfs, buffer, buffer_size);

    uint64_t start_sectors = 0U;
    char numeric_path[PATH_MAX];
    const int start_length = snprintf(
        numeric_path, sizeof(numeric_path), "%s/start", sysfs);
    if (start_length >= 0 && (size_t)start_length < sizeof(numeric_path))
        (void)infiltratr_read_u64_file(numeric_path, &start_sectors);

    uint64_t size_bytes = 0U;
    if (!ld_sysfs_size_bytes(sysfs, &size_bytes))
        return false;

    const int written = snprintf(
        buffer, buffer_size, "block-hw:%s|%s|%" PRIu64 "|%" PRIu64,
        info.wwn, info.serial, start_sectors, size_bytes);
    if (written < 0 || (size_t)written >= buffer_size) {
        if (written >= 0) errno = ENAMETOOLONG;
        buffer[0] = '\0';
        return false;
    }
    return true;
}

static bool ld_stable_block_alias(dev_t device_number,
                                  char *buffer, size_t buffer_size)
{
    if (buffer == NULL || buffer_size == 0U) return false;
    buffer[0] = '\0';
    /*
     * Partition UUID is the strongest ordinary partition identity because it
     * is unique to the partition rather than the parent hardware. Filesystem
     * UUID is the next best stable alias. Whole disks normally have neither,
     * so they fall back to hardware by-id; mapper names remain last.
     */
    const char *roots[] = {
        "/dev/disk/by-partuuid",
        "/dev/disk/by-uuid",
        "/dev/disk/by-id",
        "/dev/mapper",
    };
    char best[PATH_MAX] = "";
    for (size_t root_index = 0U;
         root_index < sizeof(roots) / sizeof(roots[0]);
         ++root_index) {
        DIR *directory = opendir(roots[root_index]);
        if (directory == NULL) continue;
        struct dirent *entry = NULL;
        while ((entry = readdir(directory)) != NULL) {
            if (entry->d_name[0] == '.') continue;
            if (strcmp(roots[root_index], "/dev/mapper") == 0 &&
                strcmp(entry->d_name, "control") == 0)
                continue;
            char candidate[PATH_MAX];
            const int length = snprintf(candidate, sizeof(candidate), "%s/%s",
                                        roots[root_index], entry->d_name);
            if (length < 0 || (size_t)length >= sizeof(candidate))
                continue;
            struct stat status;
            if (stat(candidate, &status) != 0 ||
                !S_ISBLK(status.st_mode) ||
                status.st_rdev != device_number)
                continue;
            if (best[0] == '\0' || strcmp(candidate, best) < 0)
                infiltratr_copy_string(best, sizeof(best), candidate);
        }
        closedir(directory);
        if (best[0] != '\0') break;
    }
    if (best[0] == '\0') return false;
    if (strlen(best) + 1U > buffer_size) {
        errno = ENAMETOOLONG;
        return false;
    }
    infiltratr_copy_string(buffer, buffer_size, best);
    return true;
}

static bool ld_legacy_block_identity_matches(dev_t device_number,
                                             const char *expected)
{
    if (expected == NULL ||
        !infiltratr_string_starts_with(expected, "block:"))
        return false;
    char legacy[64];
    const int length = snprintf(legacy, sizeof(legacy), "block:%u:%u",
                                major(device_number), minor(device_number));
    return length > 0 && (size_t)length < sizeof(legacy) &&
           strcmp(legacy, expected) == 0;
}

int ld_device_format_identity(const LdDevice *device,
                              char *buffer, size_t buffer_size) {
    if (device == NULL || device->fd < 0 || buffer == NULL ||
        buffer_size == 0U) {
        errno = EINVAL;
        return -1;
    }

    int written = 0;
    if (device->is_block) {
        char stable[PATH_MAX];
        if (ld_stable_block_hardware_identity(
                device->device_number, stable, sizeof(stable))) {
            written = snprintf(buffer, buffer_size, "%s", stable);
        } else if (ld_stable_block_alias(device->device_number,
                                         stable, sizeof(stable))) {
            written = snprintf(buffer, buffer_size, "block-id:%s", stable);
        } else {
            written = snprintf(buffer, buffer_size, "block:%u:%u",
                               major(device->device_number),
                               minor(device->device_number));
        }
    } else {
        written = snprintf(buffer, buffer_size, "file:%llu:%llu",
                           (unsigned long long)device->host_device,
                           (unsigned long long)device->inode);
    }
    if (written < 0) {
        errno = EIO;
        return -1;
    }
    if ((size_t)written >= buffer_size) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}

int ld_fd_format_identity(int fd, char *buffer, size_t buffer_size) {
    if (fd < 0 || buffer == NULL || buffer_size == 0U) {
        errno = EINVAL;
        return -1;
    }

    struct stat status;
    if (fstat(fd, &status) != 0) return -1;
    const bool block = S_ISBLK(status.st_mode);
    if (!block && !S_ISREG(status.st_mode)) {
        errno = EINVAL;
        return -1;
    }

    const LdDevice snapshot = {
        .fd = fd,
        .path = NULL,
        .writable = false,
        .is_block = block,
        .size_bytes = 0U,
        .device_number = block ? status.st_rdev : 0,
        .host_device = status.st_dev,
        .inode = status.st_ino,
    };
    return ld_device_format_identity(&snapshot, buffer, buffer_size);
}

bool ld_device_matches_identity(const LdDevice *device,
                                const char *expected_identity,
                                uint64_t expected_size) {
    if (device == NULL || device->fd < 0 || expected_identity == NULL)
        return false;
    if (expected_size != 0U && device->size_bytes != expected_size)
        return false;
    if (device->is_block &&
        ld_legacy_block_identity_matches(device->device_number,
                                         expected_identity))
        return true;
    /* An already captured MMC-CID binding is cheap to revalidate even at
     * each filesystem durability barrier. Require the same open block fd,
     * its current ioctl capacity, current card CID and partition geometry.
     * If CID/sysfs disappears or changes, fail closed; never fall back to
     * matching a weaker block alias or recycled major:minor identifier. */
    if (device->is_block &&
        infiltratr_string_starts_with(expected_identity,
                                      "block-hw:mmc-cid:")) {
        struct stat opened;
        uint64_t actual_bytes = 0;
        char sysfs[PATH_MAX], current[256];
        if (fstat(device->fd, &opened) != 0 ||
            !S_ISBLK(opened.st_mode) ||
            opened.st_rdev != device->device_number ||
            ld_fd_size_bytes(device->fd, &actual_bytes) != 0 ||
            actual_bytes != device->size_bytes ||
            !ld_resolve_sysfs_device(device->device_number, sysfs,
                                     sizeof(sysfs)) ||
            !ld_mmc_identity_from_sysfs(sysfs, current, sizeof(current)))
            return false;
        return strcmp(current, expected_identity) == 0;
    }
    char identity[PATH_MAX + 32U];
    return ld_device_format_identity(device, identity, sizeof(identity)) == 0 &&
           strcmp(identity, expected_identity) == 0;
}

bool ld_fd_matches_identity(int fd, const char *expected_identity,
                            uint64_t expected_size) {
    if (fd < 0 || expected_identity == NULL) return false;
    uint64_t size = 0U;
    if (ld_fd_size_bytes(fd, &size) != 0) return false;
    if (expected_size != 0U && size != expected_size) return false;
    struct stat status;
    if (fstat(fd, &status) != 0) return false;

    if (S_ISBLK(status.st_mode) &&
        ld_legacy_block_identity_matches(status.st_rdev, expected_identity))
        return true;
    char identity[PATH_MAX + 32U];
    return ld_fd_format_identity(fd, identity, sizeof(identity)) == 0 &&
           strcmp(identity, expected_identity) == 0;
}

int ld_device_open_verified_fd(const char *path, bool writable,
                               const char *expected_identity,
                               uint64_t expected_size) {
    LdDevice device;
    if (ld_device_try_open(path, writable, &device) != 0)
        return -1;
    if (expected_identity != NULL &&
        !ld_device_matches_identity(&device, expected_identity, expected_size)) {
        ld_device_close(&device);
        errno = ESTALE;
        return -1;
    }
    const int fd = device.fd;
    device.fd = -1;
    ld_device_close(&device);
    return fd;
}

int ld_device_capture_binding(const char *path, char **canonical_path,
                              char **identity, uint64_t *size_bytes) {
    if (path == NULL || canonical_path == NULL || identity == NULL ||
        size_bytes == NULL) {
        errno = EINVAL;
        return -1;
    }
    *canonical_path = NULL;
    *identity = NULL;
    *size_bytes = 0U;

    LdDevice device;
    if (ld_device_try_open(path, false, &device) != 0)
        return -1;
    if (device.size_bytes == 0U) {
        ld_device_close(&device);
        errno = EINVAL;
        return -1;
    }

    char text[PATH_MAX + 32U];
    if (ld_device_format_identity(&device, text, sizeof(text)) != 0) {
        const int failure = errno;
        ld_device_close(&device);
        errno = failure;
        return -1;
    }
    char *copied_identity = strdup(text);
    if (copied_identity == NULL) {
        const int failure = errno;
        ld_device_close(&device);
        errno = failure;
        return -1;
    }

    char stable_path[PATH_MAX];
    if (device.is_block &&
        ld_stable_block_alias(device.device_number,
                              stable_path, sizeof(stable_path))) {
        *canonical_path = strdup(stable_path);
        if (*canonical_path == NULL) {
            const int failure = errno;
            free(copied_identity);
            ld_device_close(&device);
            errno = failure;
            return -1;
        }
    } else {
        *canonical_path = device.path;
        device.path = NULL;
    }
    *identity = copied_identity;
    *size_bytes = device.size_bytes;
    ld_device_close(&device);
    return 0;
}

LdDevice ld_device_open(const char *path, bool writable) {
    LdDevice device;
    if (ld_device_try_open(path, writable, &device) != 0)
        ld_die_errno("open target");
    return device;
}

void ld_device_close(LdDevice *device) {
    if (device == NULL) return;
    if (device->fd >= 0 && close(device->fd) != 0) ld_warn_errno("close target");
    free(device->path);
    memset(device, 0, sizeof(*device));
    device->fd = -1;
}

bool ld_device_is_rotational(const LdDevice *device) {
    if (!device->is_block) return false;
    char path[128];
    snprintf(path, sizeof(path), "/sys/dev/block/%u:%u/queue/rotational",
             major(device->device_number), minor(device->device_number));
    uint64_t value = 0;
    return infiltratr_read_u64_file(path, &value) && value != 0;
}

bool ld_device_is_serial_flash(const LdDevice *device) {
    return infiltratr_string_starts_with(
        infiltratr_path_basename(device->path), "mmcblk");
}

static void ld_discovery_hints(LdBlockNode *node, const char *sysfs)
{
    char path[PATH_MAX];
    int n = snprintf(path, sizeof path, "%s/uevent", sysfs);
    if (n < 0 || (size_t)n >= sizeof path) return;
    FILE *source = fopen(path, "r");
    char *line = NULL;
    size_t cap = 0;
    if (source) {
        while (getline(&line, &cap, source) >= 0) {
            infiltratr_trim_line_end(line);
            if (!strncmp(line, "PARTNAME=", 9) && strlen(line + 9) < sizeof node->partlabel)
                memcpy(node->partlabel, line + 9, strlen(line + 9) + 1u);
        }
        fclose(source);
    }
    /* The desktop may show cached identifiers until the selected provider
     * probes the volume. Never fill the kernel partition name from a cache. */
    n = snprintf(path, sizeof path, "/run/udev/data/b%u:%u",
                 major(node->number), minor(node->number));
    if (n > 0 && (size_t)n < sizeof path && (source = fopen(path, "r")) != NULL) {
        while (getline(&line, &cap, source) >= 0) {
            infiltratr_trim_line_end(line);
            char *value = strchr(line, '=');
            if (!value) continue;
            *value++ = 0;
            if (!strcmp(line, "E:ID_FS_LABEL"))
                infiltratr_copy_string(node->label, sizeof node->label, value);
            if (!strcmp(line, "E:ID_FS_TYPE"))
                infiltratr_copy_string(node->filesystem, sizeof node->filesystem, value);
            if (!strcmp(line, "E:ID_FS_UUID"))
                infiltratr_copy_string(node->uuid, sizeof node->uuid, value);
            if (!strcmp(line, "E:ID_PART_ENTRY_UUID"))
                infiltratr_copy_string(node->partuuid, sizeof node->partuuid, value);
        }
        fclose(source);
    }
    free(line);
}

void ld_block_inventory_free(LdBlockInventory *inventory)
{
    if (inventory) free(inventory->nodes);
    free(inventory);
}

static int ld_node_compare(const void *a, const void *b)
{
    return strcmp(((const LdBlockNode *)a)->path, ((const LdBlockNode *)b)->path);
}

static bool ld_node_from_sysfs(const char *path, dev_t expected, LdBlockNode *node)
{
    char sysfs[PATH_MAX], attr[PATH_MAX], parent[PATH_MAX];
    struct stat st;
    bool child = false;
    memset(node, 0, sizeof *node);
    if (stat(path, &st) || !S_ISBLK(st.st_mode) ||
        (expected && st.st_rdev != expected) ||
        !ld_resolve_sysfs_device(st.st_rdev, sysfs, sizeof sysfs) ||
        !ld_sysfs_is_partition(sysfs, &child) ||
        !ld_sysfs_size_bytes(sysfs, &node->bytes) || !node->bytes ||
        strlen(path) >= sizeof node->path) return false;
    infiltratr_copy_string(node->path, sizeof node->path, path);
    node->number = st.st_rdev;
    node->parent = st.st_rdev;
    node->leaf = true;
    if (child) {
        int n = snprintf(attr, sizeof attr, "%s/start", sysfs);
        if (n < 0 || (size_t)n >= sizeof attr ||
            !infiltratr_read_u64_file(attr, &node->start)) return false;
        char *slash = strrchr(sysfs, '/');
        if (!slash || slash == sysfs) return false;
        *slash = '\0';
        n = snprintf(attr, sizeof attr, "%s/dev", sysfs);
        if (n < 0 || (size_t)n >= sizeof attr ||
            !ld_read_sysfs_device(attr, &node->parent)) return false;
        n = snprintf(parent, sizeof parent, "/dev/%s", infiltratr_path_basename(sysfs));
        *slash = '/';
        struct stat disk;
        if (n < 0 || (size_t)n >= sizeof parent || stat(parent, &disk) ||
            !S_ISBLK(disk.st_mode) || disk.st_rdev != node->parent ||
            ld_block_device_info(parent, &node->disk)) return false;
        uint64_t ro = 0;
        n = snprintf(attr, sizeof attr, "%s/ro", sysfs);
        if (n < 0 || (size_t)n >= sizeof attr || !infiltratr_read_u64_file(attr, &ro))
            return false;
        if (ro) node->disk.read_only = true;
    } else if (ld_block_device_info(path, &node->disk)) return false;
    ld_discovery_hints(node, sysfs);
    return true;
}

static bool ld_add_node(LdBlockInventory *view, const LdBlockNode *node)
{
    if (view->count == SIZE_MAX / sizeof *view->nodes) return false;
    void *next = realloc(view->nodes, (view->count + 1u) * sizeof *view->nodes);
    if (!next) return false;
    view->nodes = next;
    view->nodes[view->count++] = *node;
    return true;
}

/* Expansion owns discovery. Recheck the device number and geometry before
 * attaching kernel safety information or displaying any label hints. */
static bool ld_discover_nodes(LdBlockInventory *view)
{
    struct {
        __typeof__(&ifs_expansion_scan) ifs_expansion_scan;
        __typeof__(&ifs_expansion_free) ifs_expansion_free;
        __typeof__(&FindConfigDev) FindConfigDev;
        __typeof__(&LockDosList) LockDosList;
        __typeof__(&NextDosEntry) NextDosEntry;
        __typeof__(&UnLockDosList) UnLockDosList;
    } functions = {0}, *api = &functions;
    LdLibrary expansion = {0}, filesystem = {0}, dos = {0};
    IfsExpansion *snapshot = NULL;
    IfsDosList *volumes = NULL;
    const IfsDevice *d = NULL;
    const IfsDosEntry *v = NULL;
    bool ok = false;
    int dir = ld_library_directory(0);
    if (dir < 0) return false;
    if (ld_library_open(&expansion, dir, "Expansion.so") ||
        LD_LIBRARY_SYMBOL(expansion, api, ifs_expansion_scan) ||
        LD_LIBRARY_SYMBOL(expansion, api, FindConfigDev) ||
        LD_LIBRARY_SYMBOL(expansion, api, ifs_expansion_free) ||
        ld_library_open(&filesystem, dir, "Filesystem.so") ||
        ld_library_open(&dos, dir, "DOS.so") ||
        LD_LIBRARY_SYMBOL(dos, api, LockDosList) ||
        LD_LIBRARY_SYMBOL(dos, api, NextDosEntry) ||
        LD_LIBRARY_SYMBOL(dos, api, UnLockDosList) ||
        api->ifs_expansion_scan(&snapshot) || !snapshot) goto done;
    while ((d = api->FindConfigDev(snapshot, d, -1, -1))) {
        LdBlockNode item;
        char path[272];
        if (!memchr(d->name, 0, sizeof d->name) || strchr(d->name, '/')) goto done;
        int length = snprintf(path, sizeof path, "/dev/%s", d->name);
        if (length < 0 || (size_t)length >= sizeof path) goto done;
        dev_t number = makedev(d->major_number, d->minor_number);
        if (!number || !ld_node_from_sysfs(path, number, &item) ||
            d->size_bytes != item.bytes || d->start_bytes % 512u ||
            d->start_bytes / 512u != item.start ||
            (d->partition != 0) != (item.parent != item.number)) continue;
        if (d->read_only) item.disk.read_only = true;
        item.system_use = true;
        if (item.parent == item.number && ld_block_device_has_system_use(path, &item.system_use))
            item.system_use = true;
        if (!ld_add_node(view, &item)) goto done;
    }
    /* Hold the read lock only while consuming the DOS list. Match both
     * kernel device numbers and volumes published by name by DOS handlers. */
    if (api->LockDosList(LDF_READ | LDF_VOLUMES, &volumes) || !volumes) goto done;
    while ((v = api->NextDosEntry(volumes, v, LDF_VOLUMES))) {
        dev_t number = makedev(v->major_number, v->minor_number);
        for (size_t i = 0; i < view->count; ++i) {
            LdBlockNode *node = &view->nodes[i];
            if (number == node->number || (v->device[0] && !strcmp(v->device, node->path + 5)))
                node->mounted = true;
        }
    }
    ok = true;
done:
    if (volumes && api->UnLockDosList(&volumes)) ok = false;
    if (snapshot) api->ifs_expansion_free(snapshot);
    ld_library_close(&dos);
    ld_library_close(&filesystem);
    ld_library_close(&expansion);
    close(dir);
    return ok;
}

/* A writer with a specific disk must independently account for every
 * partition, including any missing from the earlier desktop snapshot. */
static bool ld_verify_disk_nodes(LdBlockInventory *view, const char *whole_disk)
{
    char root[PATH_MAX];
    LdBlockNode item;
    if (!ld_node_from_sysfs(whole_disk, 0, &item) || item.parent != item.number ||
        !item.disk.whole_disk || !ld_add_node(view, &item) ||
        !ld_resolve_sysfs_device(item.number, root, sizeof root)) return false;
    dev_t parent = item.number;
    DIR *dir = opendir(root);
    if (!dir) return false;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            int err = errno;
            return !closedir(dir) && !err;
        }
        const char *name = entry->d_name;
        if (name[0] == '.') continue;
        dev_t expected = 0;
        char attr[PATH_MAX], path[272];
        int length = snprintf(attr, sizeof attr, "%s/%s/partition", root, name);
        if (length < 0 || (size_t)length >= sizeof attr) break;
        if (access(attr, F_OK)) {
            if (errno == ENOENT || errno == ENOTDIR) continue;
            break;
        }
        length = snprintf(attr, sizeof attr, "%s/%s/dev", root, name);
        if (length < 0 || (size_t)length >= sizeof attr ||
            !ld_read_sysfs_device(attr, &expected)) break;
        length = snprintf(path, sizeof path, "/dev/%s", name);
        if (length < 0 || (size_t)length >= sizeof path ||
            !ld_node_from_sysfs(path, expected, &item) || item.parent != parent ||
            item.number == parent || !ld_add_node(view, &item)) break;
    }
    (void)closedir(dir);
    return false;
}

LdBlockInventory *ld_block_inventory(const char *whole_disk)
{
    LdBlockInventory *view = calloc(1u, sizeof *view);
    if (!view) return NULL;
    if (!(whole_disk ? ld_verify_disk_nodes(view, whole_disk) : ld_discover_nodes(view)))
        goto fail;
    for (size_t i = 0; i < view->count; ++i)
        for (size_t j = 0; j < view->count; ++j)
            if (i != j && view->nodes[j].parent == view->nodes[i].number)
                view->nodes[i].leaf = false;
    if (!whole_disk) {
        FILE *mounts = fopen("/proc/self/mountinfo", "r");
        if (mounts) {
            char *line = NULL;
            size_t cap = 0;
            /* A kernel alias can add a restriction but cannot clear a DOS mount. */
            while (getline(&line, &cap, mounts) >= 0) {
                unsigned a, b;
                if (sscanf(line, "%*s %*s %u:%u", &a, &b) != 2) break;
                dev_t number = makedev(a, b);
                const char *suffix = strstr(line, " - ");
                char source[PATH_MAX];
                struct stat st;
                dev_t mapped = 0;
                if (suffix && sscanf(suffix + 3, "%*s %4095s", source) == 1 &&
                    !stat(source, &st) && S_ISBLK(st.st_mode)) mapped = st.st_rdev;
                for (size_t i = 0; i < view->count; ++i)
                    if (view->nodes[i].number == number || view->nodes[i].number == mapped)
                        view->nodes[i].mounted = true;
            }
            if (!feof(mounts) || ferror(mounts))
                for (size_t i = 0; i < view->count; ++i) view->nodes[i].mounted = true;
            free(line);
            fclose(mounts);
        } else {
            for (size_t i = 0; i < view->count; ++i) view->nodes[i].mounted = true;
        }
    }
    if (view->count > 1u)
        qsort(view->nodes, view->count, sizeof *view->nodes, ld_node_compare);
    return view;
fail:
    ld_block_inventory_free(view);
    return NULL;
}
