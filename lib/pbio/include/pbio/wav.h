// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

/**
 * @addtogroup Wav pbio/wav: WAV sound file decoding
 *
 * Reads the header of a WAV file and turns its data into mono 16-bit samples.
 *
 * This module has no hardware dependencies and does not know where the bytes
 * come from.
 * @{
 */

#ifndef _PBIO_WAV_H_
#define _PBIO_WAV_H_

#include <stdint.h>

#include <pbio/error.h>

/** Highest sample rate that the decoder puts out, in Hz. */
#define PBIO_WAV_MAX_OUTPUT_RATE 16000

/**
 * Reads the next bytes of the file.
 *
 * @param [in]  context  Value given to pbio_wav_read_header().
 * @param [out] buffer   Receives the data.
 * @param [in]  size     Number of bytes wanted.
 * @param [out] done     Number of bytes read; less than @p size at the end.
 * @return               ::PBIO_SUCCESS or an error.
 */
typedef pbio_error_t (*pbio_wav_read_t)(void *context, uint8_t *buffer, uint32_t size, uint32_t *done);

/** The format of a WAV file. */
typedef struct {
    /** Sample rate in Hz. */
    uint32_t sample_rate;
    /** 1 for mono, 2 for stereo. */
    uint8_t channels;
    /** Bytes per sample of one channel: 1 (unsigned) or 2 (signed). */
    uint8_t sample_bytes;
    /** Position of the sound data in the file. */
    uint32_t data_offset;
    /** Size of the sound data in bytes, as the header gives it. */
    uint32_t data_size;
} pbio_wav_format_t;

/** Turns the sound data of one file into mono 16-bit samples. */
typedef struct {
    uint8_t channels;
    uint8_t sample_bytes;
    /** Input frames that are averaged into one output sample. */
    uint8_t divider;
    /** Bytes of a frame that was split between two calls. */
    uint8_t carry[4];
    uint8_t carry_size;
    /** Sum and count of the frames collected for the next output sample. */
    int32_t sum;
    uint8_t sum_count;
} pbio_wav_decoder_t;

/**
 * Reads the header from the start of a file. Afterwards, the read position is
 * at the sound data.
 *
 * @param [in]  read     Read function.
 * @param [in]  context  Passed to @p read.
 * @param [out] format   The format.
 * @return               ::PBIO_SUCCESS, ::PBIO_ERROR_NOT_SUPPORTED if this is
 *                       not a WAV file that can be played (it must be
 *                       uncompressed, 8 or 16 bit, mono or stereo, 4000 to
 *                       48000 Hz), or the error from reading.
 */
pbio_error_t pbio_wav_read_header(pbio_wav_read_t read, void *context, pbio_wav_format_t *format);

/**
 * Prepares a decoder for a file.
 *
 * @param [out] decoder  The decoder.
 * @param [in]  format   The format of the file.
 * @return               The sample rate of the output in Hz. Files above
 *                       ::PBIO_WAV_MAX_OUTPUT_RATE are reduced by a whole
 *                       factor.
 */
uint32_t pbio_wav_decoder_init(pbio_wav_decoder_t *decoder, const pbio_wav_format_t *format);

/**
 * Decodes sound data. All of the data is consumed.
 *
 * @param [in]  decoder  The decoder.
 * @param [in]  data     The next bytes of sound data.
 * @param [in]  size     Number of bytes.
 * @param [out] samples  Receives the samples. Must have room for @p size
 *                       samples.
 * @return               Number of samples written.
 */
uint32_t pbio_wav_decoder_decode(pbio_wav_decoder_t *decoder, const uint8_t *data, uint32_t size, int16_t *samples);

#endif // _PBIO_WAV_H_

/** @} */
