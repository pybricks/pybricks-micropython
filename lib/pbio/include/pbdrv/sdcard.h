// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

/**
 * @addtogroup SDCardDriver Driver: SD card
 *
 * Reads sectors from a memory card. There is no function that writes, so the
 * contents of a card cannot be damaged.
 * @{
 */

#ifndef _PBDRV_SDCARD_H_
#define _PBDRV_SDCARD_H_

#include <stdbool.h>
#include <stdint.h>

#include <pbdrv/config.h>
#include <pbio/error.h>

/** Size of one sector in bytes. */
#define PBDRV_SDCARD_SECTOR_SIZE 512

/** What the driver is doing with the card slot. */
typedef enum {
    /** No card answered. The driver keeps looking. */
    PBDRV_SDCARD_STATE_NO_CARD,
    /** A card is being started. */
    PBDRV_SDCARD_STATE_STARTING,
    /** A card is ready for reading. */
    PBDRV_SDCARD_STATE_READY,
} pbdrv_sdcard_state_t;

/** Details for finding out why a card does not work. */
typedef struct {
    pbdrv_sdcard_state_t state;
    /** Counts the times a card became ready. Changes when a card is swapped. */
    uint32_t generation;
    /** True for SDHC and SDXC cards (above 2 GB). */
    bool high_capacity;
    /** Number of the last command that failed, or -1. */
    int8_t failed_command;
    /** The error of that command. */
    pbio_error_t failed_error;
    /** Controller status bits at that failure. */
    uint32_t failed_status;
} pbdrv_sdcard_info_t;

#if PBDRV_CONFIG_SDCARD

/**
 * Gets the state of the card and details of the last failure.
 *
 * @param [out] info  The details.
 */
void pbdrv_sdcard_get_info(pbdrv_sdcard_info_t *info);

/**
 * Reads one sector. This waits until the card has answered, which normally
 * takes about a millisecond.
 *
 * @param [in]  lba     Sector number.
 * @param [out] buffer  Receives ::PBDRV_SDCARD_SECTOR_SIZE bytes.
 * @return              ::PBIO_SUCCESS, ::PBIO_ERROR_NO_DEV if no card is
 *                      ready, ::PBIO_ERROR_IO or ::PBIO_ERROR_TIMEDOUT if
 *                      reading failed. After a failure the card is started
 *                      again in the background.
 */
pbio_error_t pbdrv_sdcard_read_sector(uint32_t lba, uint8_t *buffer);

#else // PBDRV_CONFIG_SDCARD

static inline void pbdrv_sdcard_get_info(pbdrv_sdcard_info_t *info) {
    *info = (pbdrv_sdcard_info_t) { .state = PBDRV_SDCARD_STATE_NO_CARD, .failed_command = -1 };
}

static inline pbio_error_t pbdrv_sdcard_read_sector(uint32_t lba, uint8_t *buffer) {
    return PBIO_ERROR_NOT_SUPPORTED;
}

#endif // PBDRV_CONFIG_SDCARD

#endif // _PBDRV_SDCARD_H_

/** @} */
