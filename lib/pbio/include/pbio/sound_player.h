// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

/**
 * @addtogroup SoundPlayer pbio/sound_player: Playing sound files
 *
 * Plays a WAV file in the background: a process reads the file bit by bit,
 * decodes it (pbio/wav) and hands the samples to the sound driver
 * (pbdrv/sound).
 *
 * The player does not care where a file is stored. It reads through a
 * function, and pbio_sound_player_play_file() is the ready-made case of a
 * file on the SD card.
 * @{
 */

#ifndef _PBIO_SOUND_PLAYER_H_
#define _PBIO_SOUND_PLAYER_H_

#include <stdbool.h>
#include <stdint.h>

#include <pbio/config.h>
#include <pbio/error.h>
#include <pbio/wav.h>

#if PBIO_CONFIG_SOUND_PLAYER

/**
 * Starts playing a WAV file that is read with the given function. A sound
 * that is playing is stopped first.
 *
 * @param [in]  read                Reads the next bytes of the file. It is
 *                                  called now for the header and later from
 *                                  the player process for the sound.
 * @param [in]  context             Passed to @p read. Must stay valid until
 *                                  the sound has ended.
 * @param [in]  sample_attenuator   The normalized attenuation to apply to get the requested volume.
 * @return                          ::PBIO_SUCCESS, ::PBIO_ERROR_NOT_SUPPORTED
 *                                  if the file is not a WAV file that can be
 *                                  played, or the error from reading.
 */
pbio_error_t pbio_sound_player_play(pbio_wav_read_t read, void *context, uint16_t sample_attenuator);

/**
 * Starts playing a WAV file from the SD card.
 *
 * @param [in]  path                Path of the file on the card.
 * @param [in]  sample_attenuator   The normalized attenuation to apply to get the requested volume.
 * @return                          ::PBIO_SUCCESS, ::PBIO_ERROR_NO_DEV if
 *                                  there is no card, ::PBIO_ERROR_INVALID_ARG
 *                                  if there is no such file,
 *                                  ::PBIO_ERROR_NOT_SUPPORTED if the card or
 *                                  the file has a format that cannot be used,
 *                                  or the error from reading.
 */
pbio_error_t pbio_sound_player_play_file(const char *path, uint16_t sample_attenuator);

/**
 * Stops the sound.
 */
void pbio_sound_player_stop(void);

/**
 * Tests whether a file is still playing.
 *
 * @return  True until the last sample has been played or the sound was
 *          stopped.
 */
bool pbio_sound_player_is_playing(void);

#else // PBIO_CONFIG_SOUND_PLAYER

static inline pbio_error_t pbio_sound_player_play(pbio_wav_read_t read, void *context, uint16_t sample_attenuator) {
    return PBIO_ERROR_NOT_SUPPORTED;
}

static inline pbio_error_t pbio_sound_player_play_file(const char *path, uint16_t sample_attenuator) {
    return PBIO_ERROR_NOT_SUPPORTED;
}

static inline void pbio_sound_player_stop(void) {
}

static inline bool pbio_sound_player_is_playing(void) {
    return false;
}

#endif // PBIO_CONFIG_SOUND_PLAYER

#endif // _PBIO_SOUND_PLAYER_H_

/** @} */
