// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

/**
 * @addtogroup AudioNames pbio/audio_names: Audio file name helpers
 * @{
 */

#ifndef _PBIO_AUDIO_NAMES_H_
#define _PBIO_AUDIO_NAMES_H_

#include <stdbool.h>
#include <stdint.h>

/** Maximum file name length in bytes (UTF-8) including the terminating zero. */
#define PBIO_AUDIO_NAMES_MAX (256)

bool pbio_audio_names_is_wav(const char *name);

void pbio_audio_names_sort(char (*names)[PBIO_AUDIO_NAMES_MAX], uint32_t n);

void pbio_audio_names_clip(const char *name, char *out, uint32_t max_chars);

#endif // _PBIO_AUDIO_NAMES_H_

/** @} */
