// SPDX-License-Identifier: GPL-3.0-or-later
/* Fixed historical matrix for explicit integration/contract tests only.
 * This object is never linked into the installed Test Media application. */
#include "test_media.h"

static const LdtmFilesystemSpec LDTM_SPECS[] = {
    {"fat12", "LD_FAT12", 255U, 200U, LDTM_CREATOR_GENERIC_V2,
     "FAT12 extended 64 KiB allocation unit profile, below the FAT16 cluster-count boundary.",0U},
    {"fat16", "LD_FAT16", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"fat32", "LD_FAT32", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"exfat", "LD_EXFAT", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"ntfs", "LD_NTFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"ext2", "LD_EXT2", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"ext3", "LD_EXT3", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"ext4", "LD_EXT4", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"xfs4", "LD_XFS4", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"xfs", "LD_XFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"btrfs", "LD_BTRFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"ofs", "LD_OFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Amiga Original File System DOS\\0; installed OFS driver uses the full 2 GiB qualification "
     "cap.",0U},
    {"ffs", "LD_FFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Amiga Fast File System DOS\\1; Common V2 driver uses the full 2 GiB qualification cap.",0U},
    {"sfs", "LD_SFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Amiga Smart File System SFS0 v3; Common V2 driver uses the standard 200 MiB "
     "heterogeneous fragmented corpus.",0U},
    {"pfs3", "LD_PFS3", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Amiga Professional File System 3; Common V2 driver uses the standard 200 MiB "
     "heterogeneous fragmented corpus in the qualified small-disk subset.",0U},
    {"hfs", "LD_HFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"hfsplus", "LD_HFSPLUS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"minix1", "LD_MINIX1", 63U, 31U, LDTM_CREATOR_GENERIC_V2, "V1 uses 16-bit zone numbers.",0U},
    {"minix2", "LD_MINIX2", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"minix3", "LD_MINIX3", 2048U, 200U, LDTM_CREATOR_GENERIC_V2, "",0U},
    {"ufs2", "LD_UFS2", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "UFS2 Common V2 provider must support the full corpus and exact fragmentation analysis.",0U},
    {"zfs", "LD_ZFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "ZFS Common V2 provider must create and verify the corpus; defragmentation is analysis-only.",0U},
    {"apfs", "LD_APFS", 256U, 128U, LDTM_CREATOR_GENERIC_V2,
     "APFS Common V2 provider must create and verify the full fragmented corpus.",0U},
    {"swap0", "LD_SWAP0", 127U, 0U, LDTM_CREATOR_NO_NAMESPACE, "Swap bitmap contains no files.",0U},
    {"swap", "LD_SWAP", 2048U, 0U, LDTM_CREATOR_NO_NAMESPACE, "Swap contains no files.",0U},
    {"ufs1", "LD_UFS1", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "UFS1 must independently support the full corpus and exact fragmentation analysis.",0U},
    {"sfs2", "LD_SFS2", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "SFS2 must independently support the full corpus and exact fragmentation analysis.",0U},
    /* New independent providers start with the standard disposable profile.
     * This is not qualification: the provider must accept default FORMAT,
     * the geometry and the entire real fragmented corpus before physical
     * media can be touched. No filesystem-specific fallback is permitted. */
    {"adfs", "LD_ADFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"bcachefs", "LD_BCACHEFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"befs", "LD_BEFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"bfs", "LD_BFS", 128U, 64U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"cpm", "LD_CPM", 0U, 0U, LDTM_CREATOR_GENERIC_V2,
     "PCW180 native floppy image with CP/M Plus user areas.",180U},
    {"efs", "LD_EFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"f2fs", "LD_F2FS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"fosfat", "LD_FOSFAT", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"gfs2", "LD_GFS2", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"hpfs", "LD_HPFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"jfs", "LD_JFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"nilfs2", "LD_NILFS2", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"ocfs2", "LD_OCFS2", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"omfs", "LD_OMFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"qnx4", "LD_QNX4", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"qnx6", "LD_QNX6", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"reiserfs", "LD_REISERFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"sysv", "LD_SYSV", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"udf", "LD_UDF", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"vmfs", "LD_VMFS", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U},
    {"vmfs6", "LD_VMFS6", 2048U, 200U, LDTM_CREATOR_GENERIC_V2,
     "Common V2 default format and real corpus qualification required.",0U}};

const LdtmFilesystemSpec *ldtm_specs(void) { return LDTM_SPECS; }
size_t ldtm_spec_count(void) { return sizeof LDTM_SPECS / sizeof LDTM_SPECS[0]; }


size_t ldtm_provider_count(void){return ldtm_spec_count();}
size_t ldtm_blocked_provider_count(void){return 0;}
const char *ldtm_blocked_provider_detail(size_t i){(void)i;return NULL;}
