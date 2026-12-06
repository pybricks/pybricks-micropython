// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

/**
 * @addtogroup SdVolume pbio/sd_volume: Files on the SD card
 *
 * Connects the read-only FAT file system (pbio/fat) to the SD card driver
 * (pbdrv/sdcard) and keeps track of card changes.
 * @{
 */

#ifndef _PBIO_SD_VOLUME_H_
#define _PBIO_SD_VOLUME_H_

#include <pbio/config.h>
#include <pbio/error.h>
#include <pbio/fat.h>

#if PBIO_CONFIG_SD_VOLUME

/**
 * Gets the file system of the card in the slot. It is read from the card the
 * first time, and again after the card was taken out.
 *
 * @param [out] volume  The volume, for use with the functions of pbio/fat.
 * @return              ::PBIO_SUCCESS, ::PBIO_ERROR_NO_DEV if there is no
 *                      card, ::PBIO_ERROR_NOT_SUPPORTED if the card is not
 *                      formatted as FAT16 or FAT32, or the error from reading.
 */
pbio_error_t pbio_sd_volume_get(pbio_fat_volume_t **volume);

#else // PBIO_CONFIG_SD_VOLUME

static inline pbio_error_t pbio_sd_volume_get(pbio_fat_volume_t **volume) {
    return PBIO_ERROR_NOT_SUPPORTED;
}

#endif // PBIO_CONFIG_SD_VOLUME

#endif // _PBIO_SD_VOLUME_H_

/** @} */
