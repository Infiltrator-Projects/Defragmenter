// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LD_DEVICE_H
#define LD_DEVICE_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#include <sys/types.h>

/*
 * Filesystem-neutral target identity and mounted-overlap safety.
 *
 * Ownership: successful ld_device_try_open()/ld_device_open() calls transfer an
 * open descriptor and an allocated canonical path to LdDevice; ld_device_close()
 * releases both. Writable block-device opens are deliberately fail-closed:
 * the target is checked for mounted overlap before and after open, the final
 * path component is not followed, and the opened descriptor must still name
 * the object inspected before open.
 *
 * Identity strings bind block devices to the strongest stable Linux device
 * alias available (/dev/disk/by-id, by-partuuid, by-uuid, or /dev/mapper),
 * falling back to major:minor only when no persistent alias exists. Regular
 * images bind by host device:inode. expected_size, when non-zero, adds a
 * capacity check. Filesystem-specific UUID/serial/geometry validation remains
 * an additional writer responsibility.
 */
typedef struct {
    int fd;
    char *path;
    bool writable;
    bool is_block;
    uint64_t size_bytes;
    dev_t device_number;
    dev_t host_device;
    ino_t inode;
} LdDevice;

typedef struct {
    uint64_t size_bytes;
    bool whole_disk;
    bool removable;
    bool read_only;
    char model[128];
    char serial[128];
    char wwn[128];
    char transport[32];
} LdBlockDeviceInfo;

/* Kernel partition coordinates use units of 512 bytes, even on 4K media.
 * A device number, parent and range, never a guessed name, bind the view.
 * Discovery hints are optional and are never authority for a write. */
typedef struct {
    char path[272], label[256], uuid[80], filesystem[80];
    char partlabel[256], partuuid[80];
    dev_t number, parent;
    uint64_t start, bytes;
    bool leaf, mounted, system_use;
    LdBlockDeviceInfo disk;
} LdBlockNode;

typedef struct {
    size_t count;
    LdBlockNode *nodes;
} LdBlockInventory;

/* An explicit whole disk constrains the walk to that disk and its direct
 * children. In that mode any missing device node invalidates the snapshot.
 * The caller releases successful results with ld_block_inventory_free. */
LdBlockInventory *ld_block_inventory(const char *whole_disk);
void ld_block_inventory_free(LdBlockInventory *inventory);

/* True when this block node, an overlapping parent/child, or a storage mapping
 * that covers it is mounted in the current namespace.
 */
bool ld_device_number_is_mounted(dev_t device_number);
bool ld_path_is_mounted(const char *path);

/*
 * Native block-device metadata used by destructive target selection.  These
 * functions read the opened device/sysfs/procfs directly; callers do not need
 * to parse external command output.  System-use detection excludes ordinary
 * removable-media mount roots (/mnt, /media, /run/media) but includes active
 * swap and every other mounted relation of the selected whole disk.
 */
int ld_block_device_info(const char *path, LdBlockDeviceInfo *info);
int ld_block_device_has_system_use(const char *path, bool *in_use);

/* Non-fatal opener. Returns 0 on success and -1 with errno on failure. */
int ld_device_try_open(const char *path, bool writable, LdDevice *device);

/* Query regular-file length or BLKGETSIZE64 capacity from an already-open fd. */
int ld_fd_size_bytes(int fd, uint64_t *size_bytes);

/* Render the stable transaction identity of an already-open target.
 * The caller owns the fixed buffer; no allocation or filesystem policy occurs.
 */
int ld_device_format_identity(const LdDevice *device,
                              char *buffer, size_t buffer_size);
int ld_fd_format_identity(int fd, char *buffer, size_t buffer_size);

bool ld_device_matches_identity(const LdDevice *device,
                                const char *expected_identity,
                                uint64_t expected_size);
bool ld_fd_matches_identity(int fd, const char *expected_identity,
                            uint64_t expected_size);

/* Open and enforce a transaction-recorded identity/capacity binding.
 * Returns an owned fd on success; the temporary LdDevice wrapper is consumed.
 */
int ld_device_open_verified_fd(const char *path, bool writable,
                               const char *expected_identity,
                               uint64_t expected_size);

/* Capture canonical path, stable object identity and capacity from one
 * validated read-only open. Returned strings are heap-owned by the caller.
 */
int ld_device_capture_binding(const char *path, char **canonical_path,
                              char **identity, uint64_t *size_bytes);

/* Fatal-policy convenience wrapper used where target-open failure aborts work. */
LdDevice ld_device_open(const char *path, bool writable);
void ld_device_close(LdDevice *device);

/* Performance hints only. They never relax correctness or safety policy. */
bool ld_device_is_rotational(const LdDevice *device);
bool ld_device_is_serial_flash(const LdDevice *device);

#endif
