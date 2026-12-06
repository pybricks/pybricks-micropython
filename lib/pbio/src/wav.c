// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

// WAV sound file decoding. See pbio/wav.h.

#include <pbio/config.h>

#if PBIO_CONFIG_WAV

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <pbio/error.h>
#include <pbio/wav.h>

#define FORMAT_PCM 0x0001
#define FORMAT_EXTENSIBLE 0xFFFE

/** Give up when the sound data does not start within this many bytes. */
#define MAX_HEADER_SIZE (256 * 1024)

static uint32_t le16(const uint8_t *p) {
    return p[0] | (p[1] << 8);
}

static uint32_t le32(const uint8_t *p) {
    return le16(p) | (le16(p + 2) << 16);
}

/** Reads exactly @p size bytes. A file that ends early is not a usable WAV. */
static pbio_error_t read_all(pbio_wav_read_t read, void *context, uint8_t *buffer, uint32_t size) {
    uint32_t done;
    pbio_error_t err = read(context, buffer, size, &done);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    return done == size ? PBIO_SUCCESS : PBIO_ERROR_NOT_SUPPORTED;
}

pbio_error_t pbio_wav_read_header(pbio_wav_read_t read, void *context, pbio_wav_format_t *format) {
    uint8_t buffer[16];
    uint32_t position = 12;
    bool have_format = false;

    pbio_error_t err = read_all(read, context, buffer, 12);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    if (memcmp(buffer, "RIFF", 4) != 0 || memcmp(buffer + 8, "WAVE", 4) != 0) {
        return PBIO_ERROR_NOT_SUPPORTED;
    }

    // The file is a list of chunks. We need "fmt " and then "data".
    while (position < MAX_HEADER_SIZE) {
        err = read_all(read, context, buffer, 8);
        if (err != PBIO_SUCCESS) {
            return err;
        }
        position += 8;
        uint32_t chunk_size = le32(buffer + 4);

        if (memcmp(buffer, "data", 4) == 0) {
            if (!have_format) {
                return PBIO_ERROR_NOT_SUPPORTED;
            }
            format->data_offset = position;
            format->data_size = chunk_size;
            return PBIO_SUCCESS;
        }

        // Chunks are padded to an even size.
        uint32_t skip = chunk_size + (chunk_size & 1);
        if (skip > MAX_HEADER_SIZE) {
            return PBIO_ERROR_NOT_SUPPORTED;
        }

        if (memcmp(buffer, "fmt ", 4) == 0) {
            if (chunk_size < 16) {
                return PBIO_ERROR_NOT_SUPPORTED;
            }
            err = read_all(read, context, buffer, 16);
            if (err != PBIO_SUCCESS) {
                return err;
            }
            position += 16;
            skip -= 16;

            uint32_t tag = le16(buffer);
            uint32_t channels = le16(buffer + 2);
            uint32_t sample_rate = le32(buffer + 4);
            uint32_t bits = le16(buffer + 14);

            // The extensible format can hold other encodings too, but with 8
            // or 16 bits it is plain PCM in practice.
            if ((tag != FORMAT_PCM && tag != FORMAT_EXTENSIBLE)
                || (channels != 1 && channels != 2)
                || (bits != 8 && bits != 16)
                || sample_rate < 4000 || sample_rate > 48000) {
                return PBIO_ERROR_NOT_SUPPORTED;
            }
            format->channels = channels;
            format->sample_bytes = bits / 8;
            format->sample_rate = sample_rate;
            have_format = true;
        }

        while (skip > 0) {
            uint32_t count = skip < sizeof(buffer) ? skip : sizeof(buffer);
            err = read_all(read, context, buffer, count);
            if (err != PBIO_SUCCESS) {
                return err;
            }
            position += count;
            skip -= count;
        }
    }

    return PBIO_ERROR_NOT_SUPPORTED;
}

uint32_t pbio_wav_decoder_init(pbio_wav_decoder_t *decoder, const pbio_wav_format_t *format) {
    decoder->channels = format->channels;
    decoder->sample_bytes = format->sample_bytes;
    decoder->divider = (format->sample_rate + PBIO_WAV_MAX_OUTPUT_RATE - 1) / PBIO_WAV_MAX_OUTPUT_RATE;
    decoder->carry_size = 0;
    decoder->sum = 0;
    decoder->sum_count = 0;
    return format->sample_rate / decoder->divider;
}

/** Converts one frame (one sample for each channel) to a mono 16-bit value. */
static int32_t frame_value(const pbio_wav_decoder_t *decoder, const uint8_t *frame) {
    int32_t value = 0;
    for (uint32_t channel = 0; channel < decoder->channels; channel++) {
        if (decoder->sample_bytes == 1) {
            // 8-bit samples are unsigned, with silence at 128.
            value += (frame[channel] - 128) * 256;
        } else {
            value += (int16_t)le16(frame + 2 * channel);
        }
    }
    return value / decoder->channels;
}

uint32_t pbio_wav_decoder_decode(pbio_wav_decoder_t *decoder, const uint8_t *data, uint32_t size, int16_t *samples) {
    uint32_t frame_size = decoder->channels * decoder->sample_bytes;
    uint32_t count = 0;

    while (size > 0) {
        const uint8_t *frame;

        if (decoder->carry_size == 0 && size >= frame_size) {
            frame = data;
            data += frame_size;
            size -= frame_size;
        } else {
            // Collect a frame that is split between two calls.
            decoder->carry[decoder->carry_size++] = *data++;
            size--;
            if (decoder->carry_size < frame_size) {
                continue;
            }
            decoder->carry_size = 0;
            frame = decoder->carry;
        }

        decoder->sum += frame_value(decoder, frame);
        if (++decoder->sum_count == decoder->divider) {
            samples[count++] = decoder->sum / decoder->divider;
            decoder->sum = 0;
            decoder->sum_count = 0;
        }
    }

    return count;
}

#endif // PBIO_CONFIG_WAV
