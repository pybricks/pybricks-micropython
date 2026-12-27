// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

/**
 * @addtogroup SdcardDriver Driver: SD card (read-only)
 * @{
 */

#ifndef _PBDRV_SDCARD_H_
#define _PBDRV_SDCARD_H_

#include <stdbool.h>
#include <stdint.h>

#include <pbdrv/config.h>
#include <pbio/error.h>

#define PBDRV_SDCARD_BLOCK_SIZE (512)

#if PBDRV_CONFIG_SDCARD

/**
 * Tells whether a card is inserted (card detect switch).
 */
bool pbdrv_sdcard_is_present(void);

/**
 * Initializes the card if needed. Safe to call repeatedly; re-initializes
 * after the card was removed.
 *
 * Blocks for up to about one second.
 *
 * @return ::PBIO_SUCCESS, ::PBIO_ERROR_NO_DEV (no card),
 *         ::PBIO_ERROR_TIMEDOUT or ::PBIO_ERROR_IO (card not usable).
 */
pbio_error_t pbdrv_sdcard_init(void);

/**
 * Reads 512-byte blocks. The card must be initialized.
 *
 * @param [in]  lba     First block.
 * @param [out] buf     Destination, @p count * 512 bytes.
 * @param [in]  count   Number of blocks.
 * @return ::PBIO_SUCCESS, ::PBIO_ERROR_NO_DEV, ::PBIO_ERROR_TIMEDOUT or
 *         ::PBIO_ERROR_IO.
 */
pbio_error_t pbdrv_sdcard_read(uint32_t lba, uint8_t *buf, uint32_t count);

/**
 * Gets the number of 512-byte blocks of the initialized card (0 if none).
 */
uint32_t pbdrv_sdcard_get_block_count(void);

#else

static inline bool pbdrv_sdcard_is_present(void) {
    return false;
}
static inline pbio_error_t pbdrv_sdcard_init(void) {
    return PBIO_ERROR_NOT_SUPPORTED;
}
static inline pbio_error_t pbdrv_sdcard_read(uint32_t lba, uint8_t *buf, uint32_t count) {
    return PBIO_ERROR_NOT_SUPPORTED;
}
static inline uint32_t pbdrv_sdcard_get_block_count(void) {
    return 0;
}

#endif // PBDRV_CONFIG_SDCARD

#endif // _PBDRV_SDCARD_H_

/** @} */
