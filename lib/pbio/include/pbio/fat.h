// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

/**
 * @addtogroup Fat pbio/fat: Read-only FAT file system
 *
 * Reads files from a FAT16 or FAT32 volume. There is no code that writes, so
 * it cannot damage a card.
 *
 * This module has no hardware dependencies. It reads sectors through a
 * callback, so it works the same on a hub and in a test on a computer.
 * @{
 */

#ifndef _PBIO_FAT_H_
#define _PBIO_FAT_H_

#include <stdbool.h>
#include <stdint.h>

#include <pbio/error.h>

/** Size of one sector in bytes. */
#define PBIO_FAT_SECTOR_SIZE 512

/** Longest file name that can be matched or listed, without the terminator. */
#define PBIO_FAT_NAME_MAX 64

/**
 * Reads one sector from the medium.
 *
 * @param [in]  lba     Sector number.
 * @param [out] buffer  Receives ::PBIO_FAT_SECTOR_SIZE bytes.
 * @return              ::PBIO_SUCCESS or an error.
 */
typedef pbio_error_t (*pbio_fat_read_sector_t)(uint32_t lba, uint8_t *buffer);

/** A mounted volume. */
typedef struct {
    pbio_fat_read_sector_t read_sector;
    /** True for FAT32, false for FAT16. */
    bool fat32;
    /** Sectors per cluster. */
    uint32_t cluster_sectors;
    /** Number of data clusters. */
    uint32_t cluster_count;
    /** First sector of the first FAT. */
    uint32_t fat_start;
    /** First sector of the data area (cluster 2). */
    uint32_t data_start;
    /** FAT16: first sector of the fixed root directory. */
    uint32_t root_start;
    /** FAT16: sectors in the fixed root directory. */
    uint32_t root_sectors;
    /** FAT32: first cluster of the root directory. */
    uint32_t root_cluster;
    /** Sector number held in @p cache, or UINT32_MAX. */
    uint32_t cached_lba;
    uint8_t cache[PBIO_FAT_SECTOR_SIZE];
} pbio_fat_volume_t;

/** An open file. */
typedef struct {
    pbio_fat_volume_t *volume;
    uint32_t size;
    uint32_t position;
    /** Cluster that holds @p position, and its index in the chain. */
    uint32_t cluster;
    uint32_t cluster_index;
} pbio_fat_file_t;

/**
 * Called for each entry when listing a directory.
 *
 * @param [in]  context  Value given to pbio_fat_list().
 * @param [in]  name     File name.
 * @param [in]  is_dir   True for a directory.
 * @param [in]  size     File size in bytes.
 */
typedef void (*pbio_fat_list_callback_t)(void *context, const char *name, bool is_dir, uint32_t size);

/**
 * Mounts a volume. The medium may hold a partition table or a bare volume.
 *
 * @param [out] volume       The volume.
 * @param [in]  read_sector  Sector read function.
 * @return                   ::PBIO_SUCCESS, ::PBIO_ERROR_NOT_SUPPORTED if
 *                           this is not FAT16 or FAT32 (for example exFAT),
 *                           or the error from reading.
 */
pbio_error_t pbio_fat_mount(pbio_fat_volume_t *volume, pbio_fat_read_sector_t read_sector);

/**
 * Opens a file for reading.
 *
 * @param [in]  volume  The volume.
 * @param [in]  path    Path such as "cat.wav" or "sounds/cat.wav". Upper and
 *                      lower case are treated the same.
 * @param [out] file    The file.
 * @return              ::PBIO_SUCCESS, ::PBIO_ERROR_INVALID_ARG if there is
 *                      no such file, or the error from reading.
 */
pbio_error_t pbio_fat_open(pbio_fat_volume_t *volume, const char *path, pbio_fat_file_t *file);

/**
 * Reads from the current position of a file.
 *
 * @param [in]  file    The file.
 * @param [out] buffer  Receives the data.
 * @param [in]  size    Number of bytes wanted.
 * @param [out] done    Number of bytes read; less than @p size at the end.
 * @return              ::PBIO_SUCCESS or the error from reading.
 */
pbio_error_t pbio_fat_read(pbio_fat_file_t *file, uint8_t *buffer, uint32_t size, uint32_t *done);

/**
 * Lists a directory.
 *
 * @param [in]  volume    The volume.
 * @param [in]  path      Directory path; "" or "/" for the root.
 * @param [in]  callback  Called for each file and directory.
 * @param [in]  context   Passed to @p callback.
 * @return                ::PBIO_SUCCESS, ::PBIO_ERROR_INVALID_ARG if there is
 *                        no such directory, or the error from reading.
 */
pbio_error_t pbio_fat_list(pbio_fat_volume_t *volume, const char *path, pbio_fat_list_callback_t callback, void *context);

#endif // _PBIO_FAT_H_

/** @} */
