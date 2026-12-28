// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

// Audio files on the SD card: file list and streaming player.

#ifndef _PBSYS_AUDIO_H_
#define _PBSYS_AUDIO_H_

#include <stdbool.h>
#include <stdint.h>

#include <pbsys/config.h>
#include <pbio/error.h>

/** Maximum number of WAV files shown in the audio tab. */
#define PBSYS_AUDIO_FILES_MAX (200)

#if PBSYS_CONFIG_AUDIO

void pbsys_audio_init(void);

/**
 * Mounts the SD card and reads the WAV files in its root directory.
 *
 * @return ::PBIO_SUCCESS, ::PBIO_ERROR_NO_DEV (no card) or
 *         ::PBIO_ERROR_FAILED (no FAT file system).
 */
pbio_error_t pbsys_audio_files_scan(void);

uint32_t pbsys_audio_files_count(void);

const char *pbsys_audio_files_name(uint32_t index);

/**
 * Starts playing a WAV file from the SD card root directory.
 *
 * @return ::PBIO_SUCCESS, ::PBIO_ERROR_NO_DEV (no card),
 *         ::PBIO_ERROR_INVALID_OP (file not found) or
 *         ::PBIO_ERROR_INVALID_ARG (unsupported format).
 */
pbio_error_t pbsys_audio_play(const char *name, uint16_t sample_attenuator);

void pbsys_audio_stop(void);

bool pbsys_audio_is_playing(void);

#else

static inline void pbsys_audio_init(void) {
}

static inline void pbsys_audio_stop(void) {
}

static inline bool pbsys_audio_is_playing(void) {
    return false;
}

#endif // PBSYS_CONFIG_AUDIO

#endif // _PBSYS_AUDIO_H_
