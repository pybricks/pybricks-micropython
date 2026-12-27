// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

/**
 * @addtogroup ExtraData pbio/extra_data: Extra data stored after the firmware
 *
 * Format written by bricks/ev3/make_bootable_image.py: "PBXD", version,
 * count, sizes[count], then each blob padded to 4 bytes.
 * @{
 */

#ifndef _PBIO_EXTRA_DATA_H_
#define _PBIO_EXTRA_DATA_H_

#include <stdint.h>

#include <pbio/error.h>

#define PBIO_EXTRA_DATA_VERSION (1)
#define PBIO_EXTRA_DATA_MAX_BLOBS (8)

typedef struct {
    uint32_t count;
    uint32_t offset[PBIO_EXTRA_DATA_MAX_BLOBS];
    uint32_t size[PBIO_EXTRA_DATA_MAX_BLOBS];
    /** Size of header plus all blobs. */
    uint32_t total;
} pbio_extra_data_t;

pbio_error_t pbio_extra_data_parse(const uint8_t *buf, uint32_t buf_size, pbio_extra_data_t *out);

#endif // _PBIO_EXTRA_DATA_H_

/** @} */
