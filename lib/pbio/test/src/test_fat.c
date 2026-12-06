// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbio/error.h>
#include <pbio/fat.h>
#include <pbio/util.h>

#include <test-pbio.h>

#include <tinytest.h>
#include <tinytest_macros.h>

// A disk in memory. Only the sectors that were written are stored; all the
// others read as zeros. This allows volumes of a realistic size.

#define DISK_SECTORS 48

static struct {
    uint32_t lba[DISK_SECTORS];
    uint8_t data[DISK_SECTORS][PBIO_FAT_SECTOR_SIZE];
    uint32_t count;
    /** Reading this sector fails. */
    uint32_t bad_lba;
} disk;

/** Gets a sector for writing. */
static uint8_t *disk_sector(uint32_t lba) {
    for (uint32_t i = 0; i < disk.count; i++) {
        if (disk.lba[i] == lba) {
            return disk.data[i];
        }
    }
    if (disk.count == DISK_SECTORS) {
        tt_abort_msg("test disk is full");
    }
    disk.lba[disk.count] = lba;
    return disk.data[disk.count++];
end:
    return disk.data[0];
}

static pbio_error_t disk_read(uint32_t lba, uint8_t *buffer) {
    if (lba == disk.bad_lba) {
        return PBIO_ERROR_IO;
    }
    memset(buffer, 0, PBIO_FAT_SECTOR_SIZE);
    for (uint32_t i = 0; i < disk.count; i++) {
        if (disk.lba[i] == lba) {
            memcpy(buffer, disk.data[i], PBIO_FAT_SECTOR_SIZE);
        }
    }
    return PBIO_SUCCESS;
}

static void put16(uint8_t *p, uint32_t value) {
    p[0] = value;
    p[1] = value >> 8;
}

static void put32(uint8_t *p, uint32_t value) {
    put16(p, value);
    put16(p + 2, value >> 16);
}

// The volume on the disk, with one sector per cluster.

#define FAT16_CLUSTERS 5000
#define FAT32_CLUSTERS 66000
#define FAT16_ROOT_ENTRIES 512

// Clusters used by the test files.
#define CLUSTER_ROOT 2
#define CLUSTER_HELLO 5
#define CLUSTER_SOUNDS 6
#define CLUSTER_LONG 7
#define CLUSTER_BIG_1 10
#define CLUSTER_BIG_2 20
#define CLUSTER_BIG_3 11

#define BIG_SIZE 1300

static struct {
    bool fat32;
    uint32_t fat_start;
    uint32_t root_start;
    uint32_t data_start;
} layout;

/** A directory that fits in one sector, and its number of entries. */
typedef struct {
    uint32_t lba;
    uint32_t count;
} dir_t;

static uint32_t cluster_lba(uint32_t cluster) {
    return layout.data_start + cluster - 2;
}

static void set_fat(uint32_t cluster, uint32_t next) {
    uint32_t offset = cluster * (layout.fat32 ? 4 : 2);
    uint8_t *p = disk_sector(layout.fat_start + offset / PBIO_FAT_SECTOR_SIZE) + offset % PBIO_FAT_SECTOR_SIZE;
    if (layout.fat32) {
        put32(p, next);
    } else {
        put16(p, next);
    }
}

static void end_chain(uint32_t cluster) {
    set_fat(cluster, layout.fat32 ? 0x0FFFFFFF : 0xFFFF);
}

static uint8_t *add_entry(dir_t *dir, const char *name, uint8_t attributes, uint32_t cluster, uint32_t size) {
    uint8_t *entry = disk_sector(dir->lba) + 32 * dir->count++;
    memcpy(entry, name, 11);
    entry[11] = attributes;
    put16(entry + 20, cluster >> 16);
    put16(entry + 26, cluster);
    put32(entry + 28, size);
    return entry;
}

/** Adds the entries that give the next entry, with short name @p name, a long name. */
static void add_long_name(dir_t *dir, const char *long_name, const char *name) {
    static const uint8_t offsets[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };

    uint8_t checksum = 0;
    for (uint32_t i = 0; i < 11; i++) {
        checksum = ((checksum & 1) << 7) + (checksum >> 1) + (uint8_t)name[i];
    }

    uint32_t length = strlen(long_name);
    uint32_t parts = (length + 12) / 13;

    for (uint32_t part = parts; part >= 1; part--) {
        uint8_t *entry = disk_sector(dir->lba) + 32 * dir->count++;
        entry[0] = part | (part == parts ? 0x40 : 0);
        entry[11] = 0x0F;
        entry[13] = checksum;
        for (uint32_t i = 0; i < 13; i++) {
            uint32_t index = (part - 1) * 13 + i;
            put16(entry + offsets[i], index < length ? (uint8_t)long_name[index] : index == length ? 0x0000 : 0xFFFF);
        }
    }
}

static uint8_t big_byte(uint32_t position) {
    return position * 7 + 3;
}

/**
 * Makes a disk with a volume and the test files on it.
 *
 * @param [in]  fat32     Whether to make FAT32 or FAT16.
 * @param [in]  base      First sector of the volume. If not 0, a partition
 *                        table points to it.
 * @param [in]  clusters  Number of clusters.
 */
static void make_disk(bool fat32, uint32_t base, uint32_t clusters) {
    memset(&disk, 0, sizeof(disk));
    disk.bad_lba = UINT32_MAX;

    uint32_t reserved = fat32 ? 32 : 1;
    uint32_t fat_sectors = ((clusters + 2) * (fat32 ? 4 : 2) + PBIO_FAT_SECTOR_SIZE - 1) / PBIO_FAT_SECTOR_SIZE;
    uint32_t root_sectors = fat32 ? 0 : FAT16_ROOT_ENTRIES * 32 / PBIO_FAT_SECTOR_SIZE;

    layout.fat32 = fat32;
    layout.fat_start = base + reserved;
    layout.root_start = layout.fat_start + fat_sectors;
    layout.data_start = layout.root_start + root_sectors;

    if (base != 0) {
        uint8_t *mbr = disk_sector(0);
        // The second entry is the one in use.
        uint8_t *partition = mbr + 446 + 16;
        partition[4] = fat32 ? 0x0C : 0x06;
        put32(partition + 8, base);
        put32(partition + 12, layout.data_start - base + clusters);
        mbr[510] = 0x55;
        mbr[511] = 0xAA;
    }

    uint8_t *boot = disk_sector(base);
    boot[0] = 0xEB;
    put16(boot + 11, PBIO_FAT_SECTOR_SIZE);
    boot[13] = 1;
    put16(boot + 14, reserved);
    boot[16] = 1;
    put16(boot + 17, fat32 ? 0 : FAT16_ROOT_ENTRIES);
    put32(boot + 32, layout.data_start - base + clusters);
    if (fat32) {
        put32(boot + 36, fat_sectors);
        put32(boot + 44, CLUSTER_ROOT);
    } else {
        put16(boot + 22, fat_sectors);
    }
    boot[510] = 0x55;
    boot[511] = 0xAA;

    dir_t root = { .lba = fat32 ? cluster_lba(CLUSTER_ROOT) : layout.root_start };
    if (fat32) {
        end_chain(CLUSTER_ROOT);
    }

    add_entry(&root, "ROBOT      ", 0x08, 0, 0);

    add_entry(&root, "HELLO   TXT", 0x20, CLUSTER_HELLO, 12);
    end_chain(CLUSTER_HELLO);
    memcpy(disk_sector(cluster_lba(CLUSTER_HELLO)), "Hello world\n", 12);

    // A deleted file.
    add_entry(&root, "\xE5LD     TXT", 0x20, CLUSTER_HELLO, 12);

    // A file in three clusters that are not in order.
    add_entry(&root, "BIG     BIN", 0x20, CLUSTER_BIG_1, BIG_SIZE);
    set_fat(CLUSTER_BIG_1, CLUSTER_BIG_2);
    set_fat(CLUSTER_BIG_2, CLUSTER_BIG_3);
    end_chain(CLUSTER_BIG_3);
    static const uint32_t big_clusters[] = { CLUSTER_BIG_1, CLUSTER_BIG_2, CLUSTER_BIG_3 };
    for (uint32_t i = 0; i < BIG_SIZE; i++) {
        disk_sector(cluster_lba(big_clusters[i / PBIO_FAT_SECTOR_SIZE]))[i % PBIO_FAT_SECTOR_SIZE] = big_byte(i);
    }

    // A directory with a file that has a long name.
    add_entry(&root, "SOUNDS     ", 0x10, CLUSTER_SOUNDS, 0);
    end_chain(CLUSTER_SOUNDS);
    dir_t sounds = { .lba = cluster_lba(CLUSTER_SOUNDS) };
    add_entry(&sounds, ".          ", 0x10, CLUSTER_SOUNDS, 0);
    add_entry(&sounds, "..         ", 0x10, 0, 0);
    add_long_name(&sounds, "A Long File Name.wav", "ALONGF~1WAV");
    add_entry(&sounds, "ALONGF~1WAV", 0x20, CLUSTER_LONG, 3);
    end_chain(CLUSTER_LONG);
    memcpy(disk_sector(cluster_lba(CLUSTER_LONG)), "abc", 3);

    // An empty file with a short name that is stored as lower case.
    add_entry(&root, "README  MD ", 0x20, 0, 0)[12] = 0x18;
}

// What a directory listing reported.
static struct {
    uint32_t count;
    char names[8][PBIO_FAT_NAME_MAX + 1];
    bool is_dir[8];
    uint32_t size[8];
} listing;

static void list_callback(void *context, const char *name, bool is_dir, uint32_t size) {
    if (listing.count < PBIO_ARRAY_SIZE(listing.names)) {
        strcpy(listing.names[listing.count], name);
        listing.is_dir[listing.count] = is_dir;
        listing.size[listing.count] = size;
    }
    listing.count++;
}

static pbio_fat_volume_t volume;

/** Checks everything that should work the same on all kinds of volume. */
static void check_volume(bool fat32) {
    pbio_fat_file_t file;
    uint8_t buffer[BIG_SIZE + 100];
    uint32_t done;

    tt_want_int_op(pbio_fat_mount(&volume, disk_read), ==, PBIO_SUCCESS);
    tt_want_int_op(volume.fat32, ==, fat32);

    // A small file, by a name in another case.
    tt_want_int_op(pbio_fat_open(&volume, "hello.txt", &file), ==, PBIO_SUCCESS);
    tt_want_int_op(file.size, ==, 12);
    tt_want_int_op(pbio_fat_read(&file, buffer, 100, &done), ==, PBIO_SUCCESS);
    tt_want_int_op(done, ==, 12);
    tt_want_int_op(memcmp(buffer, "Hello world\n", 12), ==, 0);
    tt_want_int_op(pbio_fat_read(&file, buffer, 100, &done), ==, PBIO_SUCCESS);
    tt_want_int_op(done, ==, 0);

    // A file in several clusters, read in pieces that do not match sectors.
    tt_want_int_op(pbio_fat_open(&volume, "/BIG.BIN", &file), ==, PBIO_SUCCESS);
    tt_want_int_op(pbio_fat_read(&file, buffer, 100, &done), ==, PBIO_SUCCESS);
    tt_want_int_op(done, ==, 100);
    tt_want_int_op(pbio_fat_read(&file, buffer + 100, 700, &done), ==, PBIO_SUCCESS);
    tt_want_int_op(done, ==, 700);
    tt_want_int_op(pbio_fat_read(&file, buffer + 800, 1000, &done), ==, PBIO_SUCCESS);
    tt_want_int_op(done, ==, BIG_SIZE - 800);
    for (uint32_t i = 0; i < BIG_SIZE; i++) {
        if (buffer[i] != big_byte(i)) {
            tt_abort_printf(("wrong data at %u", (unsigned)i));
        }
    }

    // The same file in whole sectors, as when streaming it.
    tt_want_int_op(pbio_fat_open(&volume, "big.bin", &file), ==, PBIO_SUCCESS);
    memset(buffer, 0, sizeof(buffer));
    for (uint32_t position = 0; position < BIG_SIZE; position += done) {
        tt_want_int_op(pbio_fat_read(&file, buffer + position, PBIO_FAT_SECTOR_SIZE, &done), ==, PBIO_SUCCESS);
        tt_assert(done > 0);
    }
    tt_want_int_op(buffer[BIG_SIZE - 1], ==, big_byte(BIG_SIZE - 1));

    // A file in a directory, by its long and its short name.
    tt_want_int_op(pbio_fat_open(&volume, "sounds/a long file name.wav", &file), ==, PBIO_SUCCESS);
    tt_want_int_op(pbio_fat_read(&file, buffer, 100, &done), ==, PBIO_SUCCESS);
    tt_want_int_op(done, ==, 3);
    tt_want_int_op(memcmp(buffer, "abc", 3), ==, 0);
    tt_want_int_op(pbio_fat_open(&volume, "SOUNDS//ALONGF~1.WAV", &file), ==, PBIO_SUCCESS);
    tt_want_int_op(file.size, ==, 3);
    // The parent directory entry of a directory in the root.
    tt_want_int_op(pbio_fat_open(&volume, "sounds/../hello.txt", &file), ==, PBIO_ERROR_INVALID_ARG);

    // An empty file.
    tt_want_int_op(pbio_fat_open(&volume, "readme.md", &file), ==, PBIO_SUCCESS);
    tt_want_int_op(pbio_fat_read(&file, buffer, 100, &done), ==, PBIO_SUCCESS);
    tt_want_int_op(done, ==, 0);

    // Things that are not there, or not files.
    tt_want_int_op(pbio_fat_open(&volume, "nope.txt", &file), ==, PBIO_ERROR_INVALID_ARG);
    tt_want_int_op(pbio_fat_open(&volume, "old.txt", &file), ==, PBIO_ERROR_INVALID_ARG);
    tt_want_int_op(pbio_fat_open(&volume, "hello.tx", &file), ==, PBIO_ERROR_INVALID_ARG);
    tt_want_int_op(pbio_fat_open(&volume, "sounds", &file), ==, PBIO_ERROR_INVALID_ARG);
    tt_want_int_op(pbio_fat_open(&volume, "hello.txt/x", &file), ==, PBIO_ERROR_INVALID_ARG);
    tt_want_int_op(pbio_fat_open(&volume, "", &file), ==, PBIO_ERROR_INVALID_ARG);

    // The root directory. The label and the deleted file are left out.
    memset(&listing, 0, sizeof(listing));
    tt_want_int_op(pbio_fat_list(&volume, "", list_callback, NULL), ==, PBIO_SUCCESS);
    tt_want_int_op(listing.count, ==, 4);
    tt_want_str_op(listing.names[0], ==, "HELLO.TXT");
    tt_want_int_op(listing.size[0], ==, 12);
    tt_want(!listing.is_dir[0]);
    tt_want_str_op(listing.names[1], ==, "BIG.BIN");
    tt_want_int_op(listing.size[1], ==, BIG_SIZE);
    tt_want_str_op(listing.names[2], ==, "SOUNDS");
    tt_want(listing.is_dir[2]);
    tt_want_str_op(listing.names[3], ==, "readme.md");

    // Another directory.
    memset(&listing, 0, sizeof(listing));
    tt_want_int_op(pbio_fat_list(&volume, "/Sounds/", list_callback, NULL), ==, PBIO_SUCCESS);
    tt_want_int_op(listing.count, ==, 1);
    tt_want_str_op(listing.names[0], ==, "A Long File Name.wav");
    tt_want_int_op(listing.size[0], ==, 3);

    tt_want_int_op(pbio_fat_list(&volume, "nope", list_callback, NULL), ==, PBIO_ERROR_INVALID_ARG);
    tt_want_int_op(pbio_fat_list(&volume, "hello.txt", list_callback, NULL), ==, PBIO_ERROR_INVALID_ARG);

end:
    ;
}

static void test_fat16(void *env) {
    make_disk(false, 0, FAT16_CLUSTERS);
    check_volume(false);
}

static void test_fat32(void *env) {
    make_disk(true, 0, FAT32_CLUSTERS);
    check_volume(true);
}

static void test_fat_partition(void *env) {
    make_disk(false, 2048, FAT16_CLUSTERS);
    check_volume(false);
    make_disk(true, 8192, FAT32_CLUSTERS);
    check_volume(true);
}

static void test_fat_not_supported(void *env) {
    // An empty disk.
    memset(&disk, 0, sizeof(disk));
    disk.bad_lba = UINT32_MAX;
    tt_want_int_op(pbio_fat_mount(&volume, disk_read), ==, PBIO_ERROR_NOT_SUPPORTED);

    // A partition table without partitions.
    uint8_t *mbr = disk_sector(0);
    mbr[510] = 0x55;
    mbr[511] = 0xAA;
    tt_want_int_op(pbio_fat_mount(&volume, disk_read), ==, PBIO_ERROR_NOT_SUPPORTED);

    // A partition with something else in it.
    mbr[446 + 4] = 0x83;
    put32(mbr + 446 + 8, 2048);
    tt_want_int_op(pbio_fat_mount(&volume, disk_read), ==, PBIO_ERROR_NOT_SUPPORTED);

    // A volume that is so small that it is FAT12.
    make_disk(false, 0, 2000);
    tt_want_int_op(pbio_fat_mount(&volume, disk_read), ==, PBIO_ERROR_NOT_SUPPORTED);
}

static void test_fat_errors(void *env) {
    pbio_fat_file_t file;
    uint8_t buffer[BIG_SIZE];
    uint32_t done;

    // The medium cannot be read at all.
    make_disk(false, 0, FAT16_CLUSTERS);
    disk.bad_lba = 0;
    tt_want_int_op(pbio_fat_mount(&volume, disk_read), ==, PBIO_ERROR_IO);

    // A sector of a file cannot be read.
    make_disk(false, 0, FAT16_CLUSTERS);
    tt_want_int_op(pbio_fat_mount(&volume, disk_read), ==, PBIO_SUCCESS);
    tt_want_int_op(pbio_fat_open(&volume, "big.bin", &file), ==, PBIO_SUCCESS);
    disk.bad_lba = cluster_lba(CLUSTER_BIG_2);
    tt_want_int_op(pbio_fat_read(&file, buffer, sizeof(buffer), &done), ==, PBIO_ERROR_IO);
    tt_want_int_op(done, ==, PBIO_FAT_SECTOR_SIZE);

    // A file whose chain of clusters ends too early.
    make_disk(true, 0, FAT32_CLUSTERS);
    end_chain(CLUSTER_BIG_1);
    tt_want_int_op(pbio_fat_mount(&volume, disk_read), ==, PBIO_SUCCESS);
    tt_want_int_op(pbio_fat_open(&volume, "big.bin", &file), ==, PBIO_SUCCESS);
    tt_want_int_op(pbio_fat_read(&file, buffer, sizeof(buffer), &done), ==, PBIO_ERROR_IO);

    // A file that starts outside of the volume.
    make_disk(false, 0, FAT16_CLUSTERS);
    put16(disk_sector(layout.root_start) + 32 + 26, FAT16_CLUSTERS + 2);
    tt_want_int_op(pbio_fat_mount(&volume, disk_read), ==, PBIO_SUCCESS);
    tt_want_int_op(pbio_fat_open(&volume, "hello.txt", &file), ==, PBIO_ERROR_IO);

    // A directory whose chain of clusters is a loop must not hang.
    make_disk(true, 0, FAT32_CLUSTERS);
    memset(disk_sector(cluster_lba(CLUSTER_ROOT)), 0xE5, PBIO_FAT_SECTOR_SIZE);
    set_fat(CLUSTER_ROOT, CLUSTER_ROOT);
    tt_want_int_op(pbio_fat_mount(&volume, disk_read), ==, PBIO_SUCCESS);
    tt_want_int_op(pbio_fat_open(&volume, "hello.txt", &file), ==, PBIO_ERROR_IO);
}

struct testcase_t pbio_fat_tests[] = {
    PBIO_TEST(test_fat16),
    PBIO_TEST(test_fat32),
    PBIO_TEST(test_fat_partition),
    PBIO_TEST(test_fat_not_supported),
    PBIO_TEST(test_fat_errors),
    END_OF_TESTCASES
};
