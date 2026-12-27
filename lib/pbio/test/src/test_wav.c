// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include <pbio/error.h>
#include <pbio/wav.h>
#include <test-pbio.h>

#include <tinytest.h>
#include <tinytest_macros.h>

// Little-endian helpers for building test files.
static uint8_t *put16(uint8_t *p, uint16_t v) {
    p[0] = v & 0xff;
    p[1] = v >> 8;
    return p + 2;
}

static uint8_t *put32(uint8_t *p, uint32_t v) {
    p = put16(p, v & 0xffff);
    return put16(p, v >> 16);
}

static uint8_t *put4cc(uint8_t *p, const char *s) {
    memcpy(p, s, 4);
    return p + 4;
}

// Builds a WAV file in buf and returns its size. If list_size > 0, a LIST
// chunk of that size is inserted between "fmt " and "data".
static uint32_t make_wav(uint8_t *buf, uint16_t format, uint16_t channels,
    uint32_t rate, uint16_t block_align, uint16_t bits, uint32_t list_size,
    const uint8_t *data, uint32_t data_size) {

    uint32_t fmt_size = format == 0x11 ? 20 : 16;
    uint8_t *p = buf;
    p = put4cc(p, "RIFF");
    uint8_t *riff_size = p;
    p += 4;
    p = put4cc(p, "WAVE");
    p = put4cc(p, "fmt ");
    p = put32(p, fmt_size);
    p = put16(p, format);
    p = put16(p, channels);
    p = put32(p, rate);
    p = put32(p, rate * block_align);
    p = put16(p, block_align);
    p = put16(p, bits);
    if (format == 0x11) {
        p = put16(p, 2); // cbSize
        p = put16(p, (block_align - 4) * 2 + 1); // samples per block
    }
    if (list_size) {
        p = put4cc(p, "LIST");
        p = put32(p, list_size);
        memset(p, 'x', list_size);
        p += list_size + (list_size & 1);
    }
    p = put4cc(p, "data");
    p = put32(p, data_size);
    memcpy(p, data, data_size);
    p += data_size;
    put32(riff_size, (uint32_t)(p - buf) - 8);
    return (uint32_t)(p - buf);
}

static uint8_t buf[1024];

static void test_wav_8bit_8k(void *env) {
    const uint8_t samples[] = { 0x80, 0xff, 0x00, 0x7f };
    uint32_t size = make_wav(buf, 1, 1, 8000, 1, 8, 0, samples, 4);
    pbio_wav_info_t info;
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_SUCCESS);
    tt_want_int_op(info.num_samples, ==, 4);
    tt_want_int_op(info.sample_rate, ==, 8000);
    tt_want_int_op(info.bits_per_sample, ==, 8);
    tt_want_int_op(info.format, ==, PBIO_WAV_FORMAT_PCM);
    tt_want(info.samples == buf + size - 4);
}

static void test_wav_16bit_22k_with_list_chunk(void *env) {
    const uint8_t samples[] = { 1, 0, 2, 0, 3, 0 };
    uint32_t size = make_wav(buf, 1, 1, 22050, 2, 16, 5, samples, 6);
    pbio_wav_info_t info;
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_SUCCESS);
    tt_want_int_op(info.num_samples, ==, 3);
    tt_want_int_op(info.sample_rate, ==, 22050);
    tt_want_int_op(info.bits_per_sample, ==, 16);
    tt_want(info.samples == buf + size - 6);
}

static void test_wav_rejects(void *env) {
    const uint8_t samples[] = { 0, 0, 0, 0 };
    pbio_wav_info_t info;
    uint32_t size;

    // stereo
    size = make_wav(buf, 1, 2, 8000, 2, 8, 0, samples, 4);
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_ERROR_INVALID_ARG);
    // 24-bit
    size = make_wav(buf, 1, 1, 8000, 3, 24, 0, samples, 3);
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_ERROR_INVALID_ARG);
    // float
    size = make_wav(buf, 3, 1, 8000, 4, 32, 0, samples, 4);
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_ERROR_INVALID_ARG);
    // 44100 Hz
    size = make_wav(buf, 1, 1, 44100, 1, 8, 0, samples, 4);
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_ERROR_INVALID_ARG);
    // 7999 Hz
    size = make_wav(buf, 1, 1, 7999, 1, 8, 0, samples, 4);
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_ERROR_INVALID_ARG);
    // too small
    size = make_wav(buf, 1, 1, 8000, 1, 8, 0, samples, 4);
    tt_want_int_op(pbio_wav_parse(buf, 43, &info), ==, PBIO_ERROR_INVALID_ARG);
    // data size larger than remaining bytes
    tt_want_int_op(pbio_wav_parse(buf, size - 1, &info), ==, PBIO_ERROR_INVALID_ARG);
    // missing data chunk: rename it
    memcpy(buf + size - 4 - 8, "junk", 4);
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_ERROR_INVALID_ARG);
    // format tags that alias supported ones when truncated to 8 bits
    size = make_wav(buf, 0x0101, 1, 8000, 1, 8, 0, samples, 4);
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_ERROR_INVALID_ARG);
    size = make_wav(buf, 0x0111, 1, 8000, 1, 4, 0, samples, 4);
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_ERROR_INVALID_ARG);
    // not RIFF / not WAVE
    size = make_wav(buf, 1, 1, 8000, 1, 8, 0, samples, 4);
    memcpy(buf, "RIFX", 4);
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_ERROR_INVALID_ARG);
    size = make_wav(buf, 1, 1, 8000, 1, 8, 0, samples, 4);
    memcpy(buf + 8, "AVI ", 4);
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_ERROR_INVALID_ARG);
}

static void test_wav_empty_data(void *env) {
    uint32_t size = make_wav(buf, 1, 1, 16000, 1, 8, 0, NULL, 0);
    pbio_wav_info_t info;
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_SUCCESS);
    tt_want_int_op(info.num_samples, ==, 0);
}

static void test_wav_ima_adpcm(void *env) {
    // One block: header predictor 100, step index 10, then nibbles
    // 1,2,3,4,5,6,7,8 (low nibble first). block_align = 4 + 4 = 8 bytes,
    // so 9 samples per block.
    const uint8_t block[] = { 100, 0, 10, 0, 0x21, 0x43, 0x65, 0x87 };
    uint32_t size = make_wav(buf, 0x11, 1, 11025, 8, 4, 0, block, sizeof(block));
    pbio_wav_info_t info;
    tt_want_int_op(pbio_wav_parse(buf, size, &info), ==, PBIO_SUCCESS);
    tt_want_int_op(info.format, ==, PBIO_WAV_FORMAT_IMA_ADPCM);
    tt_want_int_op(info.bits_per_sample, ==, 4);
    tt_want_int_op(info.block_align, ==, 8);
    tt_want_int_op(info.num_samples, ==, 9);

    // Reference generated with CPython audioop.adpcm2lin from state (100, 10).
    const int16_t expected[] = { 100, 106, 116, 130, 145, 168, 208, 291, 279 };
    int16_t out[16];
    pbio_wav_adpcm_t dec;
    pbio_wav_adpcm_init(&dec, &info);
    // Decode in two parts to exercise resuming mid-block.
    uint32_t n = pbio_wav_adpcm_decode(&dec, out, 4);
    tt_want_int_op(n, ==, 4);
    n += pbio_wav_adpcm_decode(&dec, out + 4, 12);
    tt_want_int_op(n, ==, 9);
    for (int i = 0; i < 9; i++) {
        tt_want_int_op(out[i], ==, expected[i]);
    }
    tt_want_int_op(pbio_wav_adpcm_decode(&dec, out, 16), ==, 0);
}

static void test_wav_header_streaming(void *env) {
    // Header plus only 10 of 1000 data bytes available.
    static uint8_t samples[1000];
    uint32_t size = make_wav(buf, 1, 1, 8000, 1, 8, 0, samples, 1000);
    (void)size;
    pbio_wav_info_t info;
    uint32_t data_offset = 0;
    tt_want_int_op(pbio_wav_parse_header(buf, 44 + 10, &info, &data_offset), ==, PBIO_SUCCESS);
    tt_want_int_op(info.num_samples, ==, 1000);
    tt_want_int_op(info.data_size, ==, 1000);
    tt_want_int_op(data_offset, ==, 44);
    tt_want(info.samples == NULL);
}

static void test_wav_header_needs_fmt(void *env) {
    static uint8_t samples[4];
    make_wav(buf, 1, 1, 8000, 1, 8, 0, samples, 4);
    pbio_wav_info_t info;
    uint32_t data_offset;
    tt_want_int_op(pbio_wav_parse_header(buf, 20, &info, &data_offset), ==, PBIO_ERROR_INVALID_ARG);
    // Unsupported formats are still rejected.
    make_wav(buf, 1, 2, 8000, 2, 8, 0, samples, 4);
    tt_want_int_op(pbio_wav_parse_header(buf, 48, &info, &data_offset), ==, PBIO_ERROR_INVALID_ARG);
}

struct testcase_t pbio_wav_tests[] = {
    PBIO_TEST(test_wav_header_streaming),
    PBIO_TEST(test_wav_header_needs_fmt),
    PBIO_TEST(test_wav_8bit_8k),
    PBIO_TEST(test_wav_16bit_22k_with_list_chunk),
    PBIO_TEST(test_wav_rejects),
    PBIO_TEST(test_wav_empty_data),
    PBIO_TEST(test_wav_ima_adpcm),
    END_OF_TESTCASES
};
