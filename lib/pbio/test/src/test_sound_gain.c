// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <pbio/sound_gain.h>
#include <test-pbio.h>

#include <tinytest.h>
#include <tinytest_macros.h>

#define RATE (16000)

static int16_t buf[RATE * 2];

static int32_t peak(const int16_t *s, uint32_t n) {
    int32_t p = 0;
    for (uint32_t i = 0; i < n; i++) {
        int32_t a = abs(s[i]);
        p = a > p ? a : p;
    }
    return p;
}

static double rms(const int16_t *s, uint32_t n) {
    double sum = 0;
    for (uint32_t i = 0; i < n; i++) {
        sum += (double)s[i] * s[i];
    }
    return sqrt(sum / n);
}

static void test_louder_normalizes_peak(void *env) {
    for (uint32_t i = 0; i < RATE; i++) {
        buf[i] = (int16_t)(8000 * sin(2 * M_PI * 300 * i / RATE));
    }
    pbio_sound_make_louder(buf, RATE);
    int32_t p = peak(buf, RATE);
    tt_want_int_op(p, >=, 31750);
    tt_want_int_op(p, <=, 31850);
}

static void test_louder_quiet_parts(void *env) {
    // 0.1 s loud burst, then 0.5 s at 1/10 of the level.
    uint32_t loud = RATE / 10, quiet = RATE / 2;
    for (uint32_t i = 0; i < loud + quiet; i++) {
        int32_t amp = i < loud ? 30000 : 3000;
        buf[i] = (int16_t)(amp * sin(2 * M_PI * 300 * i / RATE));
    }
    double quiet_in = rms(buf + loud + quiet / 2, quiet / 2);
    pbio_sound_make_louder(buf, loud + quiet);
    double quiet_out = rms(buf + loud + quiet / 2, quiet / 2);
    // Quiet part is raised clearly relative to the loud part.
    tt_want(quiet_out >= 3 * quiet_in);
}

static void test_louder_steady_tone_clean(void *env) {
    // Steady quiet tone: after settling, still a clean sine.
    for (uint32_t i = 0; i < RATE; i++) {
        buf[i] = (int16_t)(3000 * sin(2 * M_PI * 200 * i / RATE));
    }
    pbio_sound_make_louder(buf, RATE);
    double num = 0, den = 0;
    for (uint32_t i = RATE / 2; i < RATE; i++) {
        double s = sin(2 * M_PI * 200 * i / RATE);
        num += buf[i] * s;
        den += s * s;
    }
    double amp = num / den, res = 0;
    for (uint32_t i = RATE / 2; i < RATE; i++) {
        double d = buf[i] - amp * sin(2 * M_PI * 200 * i / RATE);
        res += d * d;
    }
    res = sqrt(res / (RATE / 2));
    tt_want(res / fabs(amp) < 0.02);
}

static void test_louder_empty(void *env) {
    pbio_sound_make_louder(buf, 0);
    tt_want(1);
}

static void test_louder_silence(void *env) {
    for (uint32_t i = 0; i < 1000; i++) {
        buf[i] = 0;
    }
    pbio_sound_make_louder(buf, 1000);
    tt_want_int_op(peak(buf, 1000), ==, 0);
}

struct testcase_t pbio_sound_gain_tests[] = {
    PBIO_TEST(test_louder_normalizes_peak),
    PBIO_TEST(test_louder_quiet_parts),
    PBIO_TEST(test_louder_steady_tone_clean),
    PBIO_TEST(test_louder_empty),
    PBIO_TEST(test_louder_silence),
    END_OF_TESTCASES
};
