// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

#include <stdio.h>
#include <string.h>

#include <pbio/audio_names.h>
#include <test-pbio.h>

#include <tinytest.h>
#include <tinytest_macros.h>

static void test_is_wav_name(void *env) {
    tt_want(pbio_audio_names_is_wav("a.wav"));
    tt_want(pbio_audio_names_is_wav("B.WAV"));
    tt_want(pbio_audio_names_is_wav("Lachen.Wav"));
    tt_want(!pbio_audio_names_is_wav("a.wave"));
    tt_want(!pbio_audio_names_is_wav("._a.wav"));
    tt_want(!pbio_audio_names_is_wav(".wav"));
    tt_want(!pbio_audio_names_is_wav("wav"));
    tt_want(!pbio_audio_names_is_wav("notes.txt"));
}

static void test_sort(void *env) {
    char names[3][PBIO_AUDIO_NAMES_MAX] = { "b.wav", "A.wav", "c.WAV" };
    pbio_audio_names_sort(names, 3);
    tt_want_str_op(names[0], ==, "A.wav");
    tt_want_str_op(names[1], ==, "b.wav");
    tt_want_str_op(names[2], ==, "c.WAV");
}

static void test_clip(void *env) {
    char out[32];
    pbio_audio_names_clip("lachen.wav", out, 18);
    tt_want_str_op(out, ==, "lachen");

    // 30 characters without extension -> 17 characters plus "~".
    pbio_audio_names_clip("abcdefghijklmnopqrstuvwxyz1234.wav", out, 18);
    tt_want_int_op(strlen(out), ==, 18);
    tt_want_str_op(out, ==, "abcdefghijklmnopq~");

    // Exactly fits.
    pbio_audio_names_clip("abcdefghijklmnopqr.WAV", out, 18);
    tt_want_str_op(out, ==, "abcdefghijklmnopqr");
}

static void test_clip_utf8(void *env) {
    char out[64];
    // "Grüße" has 5 characters but 7 bytes; it fits in 5 characters.
    pbio_audio_names_clip("Grüße.wav", out, 5);
    tt_want_str_op(out, ==, "Grüße");

    // Clipping counts characters and never splits a multi-byte character:
    // 4 characters plus "~".
    pbio_audio_names_clip("Größenwahn.wav", out, 5);
    tt_want_str_op(out, ==, "Größ~");
}

static void test_long_name_fits(void *env) {
    // Names up to 255 bytes must fit the list entries.
    tt_want_int_op(PBIO_AUDIO_NAMES_MAX, >=, 256);
}

struct testcase_t pbio_audio_names_tests[] = {
    PBIO_TEST(test_clip_utf8),
    PBIO_TEST(test_long_name_fits),
    PBIO_TEST(test_is_wav_name),
    PBIO_TEST(test_sort),
    PBIO_TEST(test_clip),
    END_OF_TESTCASES
};
