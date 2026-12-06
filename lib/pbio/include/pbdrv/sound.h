// SPDX-License-Identifier: MIT
// Copyright (c) 2020 The Pybricks Authors

/**
 * @addtogroup SoundDriver Driver: Sound
 * @{
 */

#ifndef _PBDRV_SOUND_H_
#define _PBDRV_SOUND_H_

#include <stdbool.h>
#include <stdint.h>

#include <pbdrv/config.h>
#include <pbio/error.h>


#if PBDRV_CONFIG_SOUND

/**
 * Starts playing a square wave until pbdrv_sound_stop() is called.
 *
 * @param [in]  frequency           The frequency of the wave in Hz.
 * @param [in]  sample_attenuator   The normalized attenuation to apply to get the requested volume.
 */
void pbdrv_beep_start(uint32_t frequency, uint16_t sample_attenuator);

#if PBDRV_CONFIG_SOUND_SAMPLED
/**
 * Starts playing a sound repeatedly until pbdrv_sound_stop() is called.
 *
 * @param [in]  data        The PCM data of the sound to play.
 * @param [in]  length      The number of samples in @p data.
 * @param [in]  sample_rate The sample rate of @p data in Hz.
 */
void pbdrv_sound_start(const uint16_t *data, uint32_t length, uint32_t sample_rate);
#endif

/**
 * Stops any currently playing sound.
 */
void pbdrv_sound_stop(void);

#if PBDRV_CONFIG_SOUND_STREAM

/**
 * Starts playing samples that are supplied bit by bit with
 * pbdrv_sound_stream_write(). Any other sound is stopped.
 *
 * @param [in]  sample_rate         The sample rate in Hz.
 * @param [in]  sample_attenuator   The normalized attenuation to apply to get the requested volume.
 * @return                          ::PBIO_SUCCESS or ::PBIO_ERROR_INVALID_ARG
 *                                  if the sample rate cannot be played.
 */
pbio_error_t pbdrv_sound_stream_start(uint32_t sample_rate, uint16_t sample_attenuator);

/**
 * Adds samples to the stream.
 *
 * @param [in]  samples     Signed 16-bit mono samples.
 * @param [in]  count       The number of samples.
 * @return                  The number of samples that were taken. This is
 *                          less than @p count when the buffer is full, and 0
 *                          when no stream is playing.
 */
uint32_t pbdrv_sound_stream_write(const int16_t *samples, uint32_t count);

/**
 * Lets the stream end by itself once all samples have been played.
 */
void pbdrv_sound_stream_finish(void);

/**
 * Tests whether a stream is playing.
 *
 * @return                  True from pbdrv_sound_stream_start() until the
 *                          stream has ended or was stopped.
 */
bool pbdrv_sound_stream_is_active(void);

#endif // PBDRV_CONFIG_SOUND_STREAM


#else // PBDRV_CONFIG_SOUND

static inline void pbdrv_beep_start(uint32_t frequency, uint16_t sample_attenuator) {
}

static inline void pbdrv_sound_start(const uint16_t *data, uint32_t length, uint32_t sample_rate) {
}

static inline void pbdrv_sound_stop(void) {
}

#endif // PBDRV_CONFIG_SOUND

#endif // _PBDRV_SOUND_H_

/** @} */
