// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

#include <stdint.h>
#include <string.h>

#include <pbio/error.h>
#include <pbio/extra_data.h>

static uint32_t get32(const uint8_t *p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

/**
 * Parses the extra data header and finds the blobs.
 *
 * @param [in]  buf        Start of the extra data.
 * @param [in]  buf_size   Number of valid bytes in @p buf.
 * @param [out] out        Blob locations.
 * @return                 ::PBIO_SUCCESS or ::PBIO_ERROR_INVALID_ARG if there
 *                         is no valid extra data.
 */
pbio_error_t pbio_extra_data_parse(const uint8_t *buf, uint32_t buf_size, pbio_extra_data_t *out) {
    if (buf_size < 12 || memcmp(buf, "PBXD", 4) || get32(buf + 4) != PBIO_EXTRA_DATA_VERSION) {
        return PBIO_ERROR_INVALID_ARG;
    }

    uint32_t count = get32(buf + 8);
    if (count == 0 || count > PBIO_EXTRA_DATA_MAX_BLOBS || buf_size < 12 + 4 * count) {
        return PBIO_ERROR_INVALID_ARG;
    }

    uint32_t offset = 12 + 4 * count;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t size = get32(buf + 12 + 4 * i);
        if (size > buf_size) {
            return PBIO_ERROR_INVALID_ARG;
        }
        out->offset[i] = offset;
        out->size[i] = size;
        offset += (size + 3) & ~3u;
        if (offset > buf_size) {
            return PBIO_ERROR_INVALID_ARG;
        }
    }
    out->count = count;
    out->total = offset;
    return PBIO_SUCCESS;
}
