// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

/**
 * @addtogroup Wav pbio/wav: Minimal WAV parser and IMA-ADPCM decoder
 *
 * Supports mono RIFF/WAVE files at 8000 to 22050 Hz with 8-bit unsigned or
 * 16-bit signed PCM, or 4-bit IMA-ADPCM.
 * @{
 */

#ifndef _PBIO_WAV_H_
#define _PBIO_WAV_H_

#include <stdint.h>

#include <pbio/error.h>

/** Supported sample encodings. */
typedef enum {
    /** Linear PCM, 8-bit unsigned or 16-bit signed little endian. */
    PBIO_WAV_FORMAT_PCM = 1,
    /** IMA (DVI) ADPCM, 4 bits per sample, block aligned. */
    PBIO_WAV_FORMAT_IMA_ADPCM = 0x11,
} pbio_wav_format_t;

/** Information about a parsed WAV file. */
typedef struct {
    /** Start of the sample data (inside the original buffer). */
    const uint8_t *samples;
    /** Size of the sample data in bytes. */
    uint32_t data_size;
    /** Number of samples. */
    uint32_t num_samples;
    /** Sample rate in Hz. */
    uint32_t sample_rate;
    /** 8 or 16 for PCM, 4 for IMA-ADPCM. */
    uint8_t bits_per_sample;
    /** Sample encoding. */
    uint8_t format;
    /** Bytes per ADPCM block (0 for PCM). */
    uint16_t block_align;
} pbio_wav_info_t;

/** IMA-ADPCM decoder state. */
typedef struct {
    const uint8_t *pos;
    const uint8_t *end;
    uint16_t block_align;
    /** Bytes left in the current block, 0 means at block start. */
    uint16_t left_in_block;
    /** True if the high nibble of the current byte is next. */
    uint8_t high_nibble;
    int8_t index;
    int16_t predictor;
} pbio_wav_adpcm_t;

pbio_error_t pbio_wav_parse(const uint8_t *data, uint32_t size, pbio_wav_info_t *info);

pbio_error_t pbio_wav_parse_header(const uint8_t *data, uint32_t available, pbio_wav_info_t *info, uint32_t *data_offset);

void pbio_wav_adpcm_init(pbio_wav_adpcm_t *dec, const pbio_wav_info_t *info);

uint32_t pbio_wav_adpcm_decode(pbio_wav_adpcm_t *dec, int16_t *out, uint32_t max_samples);

#endif // _PBIO_WAV_H_

/** @} */
