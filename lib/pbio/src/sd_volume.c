// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

// Files on the SD card. See pbio/sd_volume.h.

#include <pbio/config.h>

#if PBIO_CONFIG_SD_VOLUME

#include <stdbool.h>
#include <stdint.h>

#include <pbdrv/sdcard.h>
#include <pbio/error.h>
#include <pbio/fat.h>
#include <pbio/sd_volume.h>

static pbio_fat_volume_t volume;
static bool mounted;
/** The card that @p volume was read from. */
static uint32_t mounted_generation;

pbio_error_t pbio_sd_volume_get(pbio_fat_volume_t **result) {
    pbdrv_sdcard_info_t info;
    pbdrv_sdcard_get_info(&info);

    if (info.state != PBDRV_SDCARD_STATE_READY) {
        return PBIO_ERROR_NO_DEV;
    }

    // The driver starts the card again after any failure and when a card is
    // put in, so a new generation means that what we know may be outdated.
    if (!mounted || mounted_generation != info.generation) {
        mounted = false;
        pbio_error_t err = pbio_fat_mount(&volume, pbdrv_sdcard_read_sector);
        if (err != PBIO_SUCCESS) {
            return err;
        }
        mounted = true;
        mounted_generation = info.generation;
    }

    *result = &volume;
    return PBIO_SUCCESS;
}

#endif // PBIO_CONFIG_SD_VOLUME
