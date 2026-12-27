// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

// Minimal WAV parser and IMA-ADPCM decoder.

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <pbio/error.h>
#include <pbio/wav.h>

#define PBIO_WAV_MIN_RATE (8000)
#define PBIO_WAV_MAX_RATE (22050)

static uint16_t get16(const uint8_t *p) {
    return p[0] | (p[1] << 8);
}

static uint32_t get32(const uint8_t *p) {
    return get16(p) | ((uint32_t)get16(p + 2) << 16);
}

/**
 * Parses a WAV file.
 *
 * @param [in]  data   The complete file.
 * @param [in]  size   Size of @p data in bytes.
 * @param [out] info   Format and location of the samples.
 * @return             ::PBIO_SUCCESS or ::PBIO_ERROR_INVALID_ARG if the file
 *                     is corrupt or not supported.
 */
static pbio_error_t pbio_wav_parse_internal(const uint8_t *data, uint32_t size, pbio_wav_info_t *info,
    uint32_t *data_offset, bool streaming) {

    if (size < 44 || memcmp(data, "RIFF", 4) || memcmp(data + 8, "WAVE", 4)) {
        return PBIO_ERROR_INVALID_ARG;
    }

    bool have_fmt = false;
    uint16_t channels = 0;
    uint16_t format = 0;
    uint16_t bits = 0;
    const uint8_t *pos = data + 12;
    const uint8_t *end = data + size;

    while (end - pos >= 8) {
        uint32_t chunk_size = get32(pos + 4);
        const uint8_t *body = pos + 8;

        bool is_data = !memcmp(pos, "data", 4);
        // When streaming, only the start of the data chunk is available.
        if (chunk_size > (uint32_t)(end - body) && !(streaming && is_data)) {
            return PBIO_ERROR_INVALID_ARG;
        }

        if (!memcmp(pos, "fmt ", 4)) {
            if (chunk_size < 16) {
                return PBIO_ERROR_INVALID_ARG;
            }
            format = get16(body);
            channels = get16(body + 2);
            info->sample_rate = get32(body + 4);
            info->block_align = get16(body + 12);
            bits = get16(body + 14);
            have_fmt = true;
        } else if (is_data) {
            if (!have_fmt || channels != 1 ||
                info->sample_rate < PBIO_WAV_MIN_RATE || info->sample_rate > PBIO_WAV_MAX_RATE) {
                return PBIO_ERROR_INVALID_ARG;
            }
            info->samples = streaming ? NULL : body;
            info->data_size = chunk_size;
            if (data_offset) {
                *data_offset = body - data;
            }
            info->format = format;
            info->bits_per_sample = bits;

            if (format == PBIO_WAV_FORMAT_PCM && (bits == 8 || bits == 16)) {
                info->block_align = 0;
                info->num_samples = chunk_size / (info->bits_per_sample / 8);
                return PBIO_SUCCESS;
            }

            if (format == PBIO_WAV_FORMAT_IMA_ADPCM && bits == 4 &&
                info->block_align > 4) {
                // Each block: 4-byte header holding the first sample, then
                // two samples per byte. A trailing partial block counts too.
                uint32_t per_block = (info->block_align - 4) * 2 + 1;
                uint32_t full = chunk_size / info->block_align;
                uint32_t rest = chunk_size % info->block_align;
                info->num_samples = full * per_block + (rest > 4 ? (rest - 4) * 2 + 1 : 0);
                return PBIO_SUCCESS;
            }

            return PBIO_ERROR_INVALID_ARG;
        }

        // Chunks are padded to an even size.
        uint32_t skip = chunk_size + (chunk_size & 1);
        if (skip > (uint32_t)(end - body)) {
            break;
        }
        pos = body + skip;
    }

    return PBIO_ERROR_INVALID_ARG;
}

pbio_error_t pbio_wav_parse(const uint8_t *data, uint32_t size, pbio_wav_info_t *info) {
    return pbio_wav_parse_internal(data, size, info, NULL, false);
}

/**
 * Parses the header of a WAV file of which only the start is available
 * (for streaming from a file).
 *
 * @param [in]  data         Start of the file.
 * @param [in]  available    Number of bytes in @p data.
 * @param [out] info         Format and size; info->samples is NULL.
 * @param [out] data_offset  Offset of the sample data in the file.
 * @return                   ::PBIO_SUCCESS or ::PBIO_ERROR_INVALID_ARG.
 */
pbio_error_t pbio_wav_parse_header(const uint8_t *data, uint32_t available, pbio_wav_info_t *info, uint32_t *data_offset) {
    return pbio_wav_parse_internal(data, available, info, data_offset, true);
}

static const int8_t ima_index_table[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8,
};

static const uint16_t ima_step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};

static int16_t ima_decode_nibble(pbio_wav_adpcm_t *dec, uint8_t nibble) {
    int32_t step = ima_step_table[dec->index];
    int32_t diff = step >> 3;
    if (nibble & 4) {
        diff += step;
    }
    if (nibble & 2) {
        diff += step >> 1;
    }
    if (nibble & 1) {
        diff += step >> 2;
    }
    int32_t value = dec->predictor + ((nibble & 8) ? -diff : diff);
    if (value > INT16_MAX) {
        value = INT16_MAX;
    } else if (value < INT16_MIN) {
        value = INT16_MIN;
    }
    dec->predictor = value;

    int32_t index = dec->index + ima_index_table[nibble];
    dec->index = index < 0 ? 0 : (index > 88 ? 88 : index);
    return dec->predictor;
}

/**
 * Prepares decoding of IMA-ADPCM data described by @p info.
 */
void pbio_wav_adpcm_init(pbio_wav_adpcm_t *dec, const pbio_wav_info_t *info) {
    dec->pos = info->samples;
    dec->end = info->samples + info->data_size;
    dec->block_align = info->block_align;
    dec->left_in_block = 0;
    dec->high_nibble = 0;
    dec->index = 0;
    dec->predictor = 0;
}

/**
 * Decodes up to @p max_samples samples.
 *
 * @return Number of samples written to @p out, 0 at the end of the data.
 */
uint32_t pbio_wav_adpcm_decode(pbio_wav_adpcm_t *dec, int16_t *out, uint32_t max_samples) {
    uint32_t n = 0;

    while (n < max_samples) {
        if (dec->left_in_block == 0) {
            // Start of a new block: the header holds the first sample.
            if (dec->end - dec->pos <= 4) {
                break;
            }
            dec->predictor = (int16_t)get16(dec->pos);
            uint8_t index = dec->pos[2];
            dec->index = index > 88 ? 88 : index;
            uint32_t remaining = dec->end - dec->pos;
            uint32_t block = remaining < dec->block_align ? remaining : dec->block_align;
            dec->pos += 4;
            dec->left_in_block = block - 4;
            dec->high_nibble = 0;
            out[n++] = dec->predictor;
            continue;
        }

        uint8_t byte = *dec->pos;
        uint8_t nibble = dec->high_nibble ? byte >> 4 : byte & 0x0f;
        out[n++] = ima_decode_nibble(dec, nibble);

        if (dec->high_nibble) {
            dec->pos++;
            dec->left_in_block--;
        }
        dec->high_nibble = !dec->high_nibble;
    }

    return n;
}
