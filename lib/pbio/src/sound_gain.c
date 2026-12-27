// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

#include <stdint.h>

#include <pbio/sound_gain.h>

#define TARGET (29000)
#define MAX_GAIN_Q12 (4 << 12)
#define NORMALIZED_PEAK (31800)

/**
 * Makes a sound louder, for the small EV3 speaker.
 *
 * Quiet parts are raised by up to 4x by a compressor with a slow envelope
 * (attack ~2 ms, release ~64 ms at 16 kHz), so the gain stays constant
 * within each waveform period and does not distort. Then the peak is
 * normalized to near full scale. Integer only (no FPU on EV3).
 *
 * @param [in,out] samples  Signed 16-bit samples, modified in place.
 * @param [in]     n        Number of samples.
 */
void pbio_sound_make_louder(int16_t *samples, uint32_t n) {
    int32_t env = 0;
    int32_t peak = 0;

    for (uint32_t i = 0; i < n; i++) {
        int32_t a = samples[i] < 0 ? -samples[i] : samples[i];
        if (a > env) {
            env += (a - env) >> 5;
        } else {
            env -= env >> 10;
        }
        int32_t gain_q12 = env > 0 ? (TARGET << 12) / env : MAX_GAIN_Q12;
        if (gain_q12 > MAX_GAIN_Q12) {
            gain_q12 = MAX_GAIN_Q12;
        }
        int32_t v = (samples[i] * gain_q12) >> 12;
        if (v > INT16_MAX) {
            v = INT16_MAX;
        } else if (v < -INT16_MAX) {
            v = -INT16_MAX;
        }
        samples[i] = v;
        a = v < 0 ? -v : v;
        if (a > peak) {
            peak = a;
        }
    }

    if (peak == 0) {
        return;
    }
    int32_t norm_q12 = (NORMALIZED_PEAK << 12) / peak;
    for (uint32_t i = 0; i < n; i++) {
        samples[i] = (samples[i] * norm_q12) >> 12;
    }
}
