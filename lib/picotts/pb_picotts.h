// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

// Small wrapper around Pico TTS for Pybricks.

#ifndef PB_PICOTTS_H
#define PB_PICOTTS_H

#include <stdbool.h>
#include <stdint.h>

#define PB_PICOTTS_SAMPLE_RATE (16000)

#define PB_PICOTTS_ERR_NO_DATA (-1)
#define PB_PICOTTS_ERR_ENGINE (-2)
#define PB_PICOTTS_ERR_INIT (-3)
#define PB_PICOTTS_ERR_VOICE (-4)
#define PB_PICOTTS_ERR_ABORTED (-5)

typedef enum {
    PB_PICOTTS_LANG_EN = 0,
    PB_PICOTTS_LANG_DE = 1,
    PB_PICOTTS_LANG_NUM,
} pb_picotts_lang_t;

/** Finds a language by code ("en", "de"). */
bool pb_picotts_lang_from_code(const char *code, pb_picotts_lang_t *lang);

/** Index of the stored blob for a lingware file name, or -1. */
int pb_picotts_blob_index(const char *file);

/**
 * Synthesizes speech for @p text (UTF-8, may contain Pico markup) into @p out
 * as 16 kHz signed 16-bit samples. Stops when @p out is full.
 *
 * @param poll  Called regularly during synthesis to keep the system alive.
 *              Returning true aborts synthesis.
 * @return      0, ::PB_PICOTTS_ERR_ABORTED or another negative error.
 */
int pb_picotts_synthesize(pb_picotts_lang_t lang, const char *text, int16_t *out,
    uint32_t max_samples, uint32_t *num_samples, bool (*poll)(void));

#endif // PB_PICOTTS_H
