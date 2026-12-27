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

#if PBDRV_CONFIG_SOUND_PCM
/**
 * Callback that provides more samples for PCM playback.
 *
 * Called from interrupt context. It must be fast and must not allocate.
 *
 * @param [in]  context      The context given to pbdrv_sound_pcm_start().
 * @param [out] buf          Buffer for signed 16-bit samples.
 * @param [in]  max_samples  Capacity of @p buf.
 * @return                   Number of samples written. 0 ends playback.
 */
typedef uint32_t (*pbdrv_sound_pcm_refill_t)(void *context, int16_t *buf, uint32_t max_samples);

/**
 * Starts one-shot playback of a mono PCM stream. Playback ends when
 * @p refill returns 0, or when pbdrv_sound_stop() or pbdrv_beep_start()
 * is called. A playback that is already running is stopped first.
 *
 * @param [in]  sample_rate         Sample rate in Hz (8000 to 22050).
 * @param [in]  sample_attenuator   Volume, same scale as pbdrv_beep_start().
 * @param [in]  refill              Provides the samples.
 * @param [in]  context             Passed to @p refill.
 * @return                          ::PBIO_SUCCESS or ::PBIO_ERROR_INVALID_ARG
 *                                  for an unsupported sample rate.
 */
pbio_error_t pbdrv_sound_pcm_start(uint32_t sample_rate, uint16_t sample_attenuator,
    pbdrv_sound_pcm_refill_t refill, void *context);

/**
 * Tells whether PCM playback is still running.
 */
bool pbdrv_sound_pcm_is_playing(void);
#endif // PBDRV_CONFIG_SOUND_PCM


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
