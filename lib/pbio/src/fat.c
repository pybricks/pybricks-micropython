// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

// Read-only FAT16/FAT32 file system. See pbio/fat.h.

#include <pbio/config.h>

#if PBIO_CONFIG_FAT

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <pbio/error.h>
#include <pbio/fat.h>

#define ENTRY_SIZE 32

#define ATTR_VOLUME 0x08
#define ATTR_DIRECTORY 0x10
#define ATTR_LONG_NAME 0x0F
#define ATTR_LONG_NAME_MASK 0x3F

/** Characters of a long name held by one directory entry. */
#define LONG_NAME_CHARS 13

static uint32_t le16(const uint8_t *p) {
    return p[0] | (p[1] << 8);
}

static uint32_t le32(const uint8_t *p) {
    return le16(p) | (le16(p + 2) << 16);
}

static char lower(char c) {
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

/** Compares a name with the first @p length characters of @p want, ignoring case. */
static bool same_name(const char *name, const char *want, size_t length) {
    for (size_t i = 0; i < length; i++) {
        if (lower(name[i]) != lower(want[i])) {
            return false;
        }
    }
    return name[length] == '\0';
}

/** Makes sure the cache holds the given sector. */
static pbio_error_t load(pbio_fat_volume_t *volume, uint32_t lba) {
    if (volume->cached_lba == lba) {
        return PBIO_SUCCESS;
    }
    volume->cached_lba = UINT32_MAX;
    pbio_error_t err = volume->read_sector(lba, volume->cache);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    volume->cached_lba = lba;
    return PBIO_SUCCESS;
}

static bool cluster_is_valid(const pbio_fat_volume_t *volume, uint32_t cluster) {
    return cluster >= 2 && cluster < volume->cluster_count + 2;
}

static uint32_t cluster_to_lba(const pbio_fat_volume_t *volume, uint32_t cluster) {
    return volume->data_start + (cluster - 2) * volume->cluster_sectors;
}

/** Gets the cluster that follows @p cluster, or 0 at the end of the chain. */
static pbio_error_t next_cluster(pbio_fat_volume_t *volume, uint32_t cluster, uint32_t *next) {
    if (!cluster_is_valid(volume, cluster)) {
        return PBIO_ERROR_IO;
    }
    uint32_t offset = cluster * (volume->fat32 ? 4 : 2);
    pbio_error_t err = load(volume, volume->fat_start + offset / PBIO_FAT_SECTOR_SIZE);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    const uint8_t *p = volume->cache + offset % PBIO_FAT_SECTOR_SIZE;
    if (volume->fat32) {
        *next = le32(p) & 0x0FFFFFFF;
        if (*next >= 0x0FFFFFF8) {
            *next = 0;
        }
    } else {
        *next = le16(p);
        if (*next >= 0xFFF8) {
            *next = 0;
        }
    }
    return PBIO_SUCCESS;
}

static bool is_boot_sector(const uint8_t *s) {
    uint32_t cluster_sectors = s[13];
    return s[510] == 0x55 && s[511] == 0xAA
           && (s[0] == 0xEB || s[0] == 0xE9)
           && le16(s + 11) == PBIO_FAT_SECTOR_SIZE
           && cluster_sectors != 0 && (cluster_sectors & (cluster_sectors - 1)) == 0
           && le16(s + 14) != 0
           && (s[16] == 1 || s[16] == 2);
}

pbio_error_t pbio_fat_mount(pbio_fat_volume_t *volume, pbio_fat_read_sector_t read_sector) {
    volume->read_sector = read_sector;
    volume->cached_lba = UINT32_MAX;

    pbio_error_t err = load(volume, 0);
    if (err != PBIO_SUCCESS) {
        return err;
    }

    // The volume either starts at sector 0 or in the first used partition.
    uint32_t base = 0;
    if (!is_boot_sector(volume->cache)) {
        if (volume->cache[510] != 0x55 || volume->cache[511] != 0xAA) {
            return PBIO_ERROR_NOT_SUPPORTED;
        }
        for (uint32_t i = 0; i < 4 && base == 0; i++) {
            const uint8_t *partition = volume->cache + 446 + 16 * i;
            if (partition[4] != 0) {
                base = le32(partition + 8);
            }
        }
        if (base == 0) {
            return PBIO_ERROR_NOT_SUPPORTED;
        }
        err = load(volume, base);
        if (err != PBIO_SUCCESS) {
            return err;
        }
        if (!is_boot_sector(volume->cache)) {
            return PBIO_ERROR_NOT_SUPPORTED;
        }
    }

    const uint8_t *s = volume->cache;
    uint32_t reserved = le16(s + 14);
    uint32_t fat_count = s[16];
    uint32_t root_entries = le16(s + 17);
    uint32_t total = le16(s + 19) ? le16(s + 19) : le32(s + 32);
    uint32_t fat_sectors = le16(s + 22) ? le16(s + 22) : le32(s + 36);

    volume->cluster_sectors = s[13];
    volume->root_sectors = (root_entries * ENTRY_SIZE + PBIO_FAT_SECTOR_SIZE - 1) / PBIO_FAT_SECTOR_SIZE;
    volume->root_cluster = le32(s + 44);

    uint32_t meta = reserved + fat_count * fat_sectors + volume->root_sectors;
    if (fat_sectors == 0 || total <= meta) {
        return PBIO_ERROR_NOT_SUPPORTED;
    }

    volume->fat_start = base + reserved;
    volume->root_start = base + reserved + fat_count * fat_sectors;
    volume->data_start = base + meta;
    volume->cluster_count = (total - meta) / volume->cluster_sectors;

    // The number of clusters alone decides the type. FAT12 is not supported.
    if (volume->cluster_count < 4085) {
        return PBIO_ERROR_NOT_SUPPORTED;
    }
    volume->fat32 = volume->cluster_count >= 65525;

    if (volume->fat32 ? !cluster_is_valid(volume, volume->root_cluster) : volume->root_sectors == 0) {
        return PBIO_ERROR_NOT_SUPPORTED;
    }

    return PBIO_SUCCESS;
}

/** What to do with the entries of a directory: find one name, or report all. */
typedef struct {
    /** Name to find (not terminated), or NULL to report all. */
    const char *want;
    size_t want_length;
    /** Results of finding. */
    bool found;
    bool is_dir;
    uint32_t cluster;
    uint32_t size;
    /** Receiver when reporting all. */
    pbio_fat_list_callback_t callback;
    void *context;
} visit_t;

/** Checksum of a short name, stored in each long-name entry that goes with it. */
static uint8_t short_name_checksum(const uint8_t *entry) {
    uint8_t sum = 0;
    for (uint32_t i = 0; i < 11; i++) {
        sum = ((sum & 1) << 7) + (sum >> 1) + entry[i];
    }
    return sum;
}

/** Converts the 8.3 name of an entry to "name.ext". */
static void get_short_name(const uint8_t *entry, char *name) {
    uint32_t length = 0;
    for (uint32_t i = 0; i < 8 && entry[i] != ' '; i++) {
        char c = i == 0 && entry[0] == 0x05 ? (char)0xE5 : (char)entry[i];
        name[length++] = entry[12] & 0x08 ? lower(c) : c;
    }
    if (entry[8] != ' ') {
        name[length++] = '.';
        for (uint32_t i = 8; i < 11 && entry[i] != ' '; i++) {
            name[length++] = entry[12] & 0x10 ? lower((char)entry[i]) : (char)entry[i];
        }
    }
    name[length] = '\0';
}

/**
 * Goes through a directory.
 *
 * @param [in]  volume       The volume.
 * @param [in]  dir_cluster  First cluster of the directory, or 0 for the
 *                           fixed root directory of FAT16.
 * @param [in]  visit        What to do with the entries.
 */
static pbio_error_t scan_dir(pbio_fat_volume_t *volume, uint32_t dir_cluster, visit_t *visit) {
    static const uint8_t long_name_offsets[LONG_NAME_CHARS] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };

    // A long name is stored in the entries just before its short entry, last
    // part first. long_parts counts the parts still expected; -1 means there
    // is no usable long name.
    char long_name[PBIO_FAT_NAME_MAX + 1];
    int32_t long_parts = -1;
    uint8_t long_checksum = 0;

    uint32_t cluster = dir_cluster;

    for (uint32_t guard = 0; guard <= volume->cluster_count; guard++) {
        uint32_t first, sectors;
        if (cluster == 0) {
            first = volume->root_start;
            sectors = volume->root_sectors;
        } else {
            if (!cluster_is_valid(volume, cluster)) {
                return PBIO_ERROR_IO;
            }
            first = cluster_to_lba(volume, cluster);
            sectors = volume->cluster_sectors;
        }

        for (uint32_t sector = 0; sector < sectors; sector++) {
            for (uint32_t offset = 0; offset < PBIO_FAT_SECTOR_SIZE; offset += ENTRY_SIZE) {
                // Loaded for each entry because the callback may read too.
                pbio_error_t err = load(volume, first + sector);
                if (err != PBIO_SUCCESS) {
                    return err;
                }
                const uint8_t *entry = volume->cache + offset;
                uint8_t attributes = entry[11];

                if (entry[0] == 0x00) {
                    // End of the directory.
                    return PBIO_SUCCESS;
                }
                if (entry[0] == 0xE5) {
                    // Deleted.
                    long_parts = -1;
                    continue;
                }

                if ((attributes & ATTR_LONG_NAME_MASK) == ATTR_LONG_NAME) {
                    int32_t part = entry[0] & 0x1F;
                    if (entry[0] & 0x40) {
                        long_parts = part;
                        long_checksum = entry[13];
                        memset(long_name, 0, sizeof(long_name));
                    }
                    if (part == 0 || part != long_parts || entry[13] != long_checksum) {
                        long_parts = -1;
                        continue;
                    }
                    uint32_t index = (part - 1) * LONG_NAME_CHARS;
                    for (uint32_t i = 0; i < LONG_NAME_CHARS; i++) {
                        uint32_t c = le16(entry + long_name_offsets[i]);
                        if (c == 0x0000 || c == 0xFFFF) {
                            // Terminator and padding.
                            continue;
                        }
                        if (index + i >= PBIO_FAT_NAME_MAX) {
                            // Too long for us. Fall back to the short name.
                            long_parts = -1;
                            break;
                        }
                        long_name[index + i] = c < 0x80 ? (char)c : '?';
                    }
                    if (long_parts > 0) {
                        long_parts--;
                    }
                    continue;
                }

                bool has_long_name = long_parts == 0 && long_checksum == short_name_checksum(entry);
                long_parts = -1;

                if (attributes & ATTR_VOLUME) {
                    continue;
                }

                char short_name[13];
                get_short_name(entry, short_name);
                if (short_name[0] == '.') {
                    // The "." and ".." entries.
                    continue;
                }

                const char *name = has_long_name ? long_name : short_name;
                bool is_dir = attributes & ATTR_DIRECTORY;
                uint32_t size = le32(entry + 28);

                if (!visit->want) {
                    visit->callback(visit->context, name, is_dir, size);
                    continue;
                }

                if (same_name(name, visit->want, visit->want_length) ||
                    same_name(short_name, visit->want, visit->want_length)) {
                    visit->found = true;
                    visit->is_dir = is_dir;
                    visit->size = size;
                    visit->cluster = le16(entry + 26);
                    if (volume->fat32) {
                        visit->cluster |= le16(entry + 20) << 16;
                    }
                    return PBIO_SUCCESS;
                }
            }
        }

        if (cluster == 0) {
            // The fixed root directory has no chain.
            return PBIO_SUCCESS;
        }
        pbio_error_t err = next_cluster(volume, cluster, &cluster);
        if (err != PBIO_SUCCESS) {
            return err;
        }
        if (cluster == 0) {
            return PBIO_SUCCESS;
        }
    }

    // The chain is longer than the volume, so it must loop.
    return PBIO_ERROR_IO;
}

static uint32_t root_dir(const pbio_fat_volume_t *volume) {
    return volume->fat32 ? volume->root_cluster : 0;
}

/**
 * Follows a path to a file or a directory.
 *
 * @param [in]  volume    The volume.
 * @param [in]  path      The path.
 * @param [in]  want_dir  Whether the path must name a directory or a file.
 * @param [out] cluster   First cluster of what was found.
 * @param [out] size      Size of the file.
 */
static pbio_error_t walk(pbio_fat_volume_t *volume, const char *path, bool want_dir, uint32_t *cluster, uint32_t *size) {
    uint32_t dir = root_dir(volume);

    for (;;) {
        while (*path == '/') {
            path++;
        }
        if (*path == '\0') {
            // The path named the directory we are in.
            if (!want_dir) {
                return PBIO_ERROR_INVALID_ARG;
            }
            *cluster = dir;
            *size = 0;
            return PBIO_SUCCESS;
        }

        size_t length = strcspn(path, "/");
        if (length > PBIO_FAT_NAME_MAX) {
            return PBIO_ERROR_INVALID_ARG;
        }

        visit_t visit = { .want = path, .want_length = length };
        pbio_error_t err = scan_dir(volume, dir, &visit);
        if (err != PBIO_SUCCESS) {
            return err;
        }
        if (!visit.found) {
            return PBIO_ERROR_INVALID_ARG;
        }
        path += length;

        if (visit.is_dir) {
            // Cluster 0 is how a directory entry refers to the root.
            dir = visit.cluster ? visit.cluster : root_dir(volume);
            continue;
        }

        while (*path == '/') {
            path++;
        }
        if (*path != '\0' || want_dir) {
            return PBIO_ERROR_INVALID_ARG;
        }
        *cluster = visit.cluster;
        *size = visit.size;
        return PBIO_SUCCESS;
    }
}

pbio_error_t pbio_fat_open(pbio_fat_volume_t *volume, const char *path, pbio_fat_file_t *file) {
    uint32_t cluster, size;
    pbio_error_t err = walk(volume, path, false, &cluster, &size);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    if (size != 0 && !cluster_is_valid(volume, cluster)) {
        return PBIO_ERROR_IO;
    }
    file->volume = volume;
    file->size = size;
    file->position = 0;
    file->cluster = cluster;
    file->cluster_index = 0;
    return PBIO_SUCCESS;
}

pbio_error_t pbio_fat_read(pbio_fat_file_t *file, uint8_t *buffer, uint32_t size, uint32_t *done) {
    pbio_fat_volume_t *volume = file->volume;
    uint32_t cluster_bytes = volume->cluster_sectors * PBIO_FAT_SECTOR_SIZE;

    *done = 0;

    while (size > 0 && file->position < file->size) {
        // Follow the chain to the cluster that holds the position.
        while (file->cluster_index < file->position / cluster_bytes) {
            uint32_t next;
            pbio_error_t err = next_cluster(volume, file->cluster, &next);
            if (err != PBIO_SUCCESS) {
                return err;
            }
            if (!cluster_is_valid(volume, next)) {
                // The chain is shorter than the file size says.
                return PBIO_ERROR_IO;
            }
            file->cluster = next;
            file->cluster_index++;
        }

        uint32_t in_cluster = file->position % cluster_bytes;
        uint32_t in_sector = in_cluster % PBIO_FAT_SECTOR_SIZE;
        uint32_t lba = cluster_to_lba(volume, file->cluster) + in_cluster / PBIO_FAT_SECTOR_SIZE;

        uint32_t count = PBIO_FAT_SECTOR_SIZE - in_sector;
        if (count > size) {
            count = size;
        }
        if (count > file->size - file->position) {
            count = file->size - file->position;
        }

        if (count == PBIO_FAT_SECTOR_SIZE) {
            // A whole sector goes straight to the caller. This leaves the
            // cached sector of the FAT in place while a file is streamed.
            pbio_error_t err = volume->read_sector(lba, buffer);
            if (err != PBIO_SUCCESS) {
                return err;
            }
        } else {
            pbio_error_t err = load(volume, lba);
            if (err != PBIO_SUCCESS) {
                return err;
            }
            memcpy(buffer, volume->cache + in_sector, count);
        }

        buffer += count;
        size -= count;
        file->position += count;
        *done += count;
    }

    return PBIO_SUCCESS;
}

pbio_error_t pbio_fat_list(pbio_fat_volume_t *volume, const char *path, pbio_fat_list_callback_t callback, void *context) {
    uint32_t cluster, size;
    pbio_error_t err = walk(volume, path, true, &cluster, &size);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    visit_t visit = { .callback = callback, .context = context };
    return scan_dir(volume, cluster, &visit);
}

#endif // PBIO_CONFIG_FAT
