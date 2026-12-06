// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbio/error.h>
#include <pbio/util.h>
#include <pbio/wav.h>

#include <test-pbio.h>

#include <tinytest.h>
#include <tinytest_macros.h>

// A file in memory.
static struct {
    uint8_t data[256];
    uint32_t size;
    uint32_t position;
} file;

static pbio_error_t file_read(void *context, uint8_t *buffer, uint32_t size, uint32_t *done) {
    uint32_t count = file.size - file.position;
    if (count > size) {
        count = size;
    }
    memcpy(buffer, file.data + file.position, count);
    file.position += count;
    *done = count;
    return PBIO_SUCCESS;
}

static void put(const void *data, uint32_t size) {
    memcpy(file.data + file.size, data, size);
    file.size += size;
}

static void put16(uint32_t value) {
    uint8_t bytes[] = { value, value >> 8 };
    put(bytes, sizeof(bytes));
}

static void put32(uint32_t value) {
    put16(value);
    put16(value >> 16);
}

static void put_start(void) {
    file.size = 0;
    file.position = 0;
    put("RIFF", 4);
    put32(0);
    put("WAVE", 4);
}

static void put_format(uint32_t tag, uint32_t channels, uint32_t sample_rate, uint32_t bits) {
    put("fmt ", 4);
    put32(16);
    put16(tag);
    put16(channels);
    put32(sample_rate);
    put32(sample_rate * channels * bits / 8);
    put16(channels * bits / 8);
    put16(bits);
}

static void put_data_header(uint32_t size) {
    put("data", 4);
    put32(size);
}

static void test_wav_header(void *env) {
    pbio_wav_format_t format;

    // The plain case: mono, 16 bit.
    put_start();
    put_format(1, 1, 16000, 16);
    put_data_header(1000);
    tt_want_int_op(pbio_wav_read_header(file_read, NULL, &format), ==, PBIO_SUCCESS);
    tt_want_int_op(format.channels, ==, 1);
    tt_want_int_op(format.sample_bytes, ==, 2);
    tt_want_int_op(format.sample_rate, ==, 16000);
    tt_want_int_op(format.data_offset, ==, 44);
    tt_want_int_op(format.data_size, ==, 1000);
    // Reading goes on at the sound data.
    tt_want_int_op(file.position, ==, 44);

    // Other chunks are skipped, including the padding after an odd size, and
    // so is the extra part of a longer format chunk.
    put_start();
    put("LIST", 4);
    put32(5);
    put("abcde", 6);
    put("fmt ", 4);
    put32(18);
    put16(1);
    put16(2);
    put32(44100);
    put32(44100 * 2);
    put16(2);
    put16(8);
    put16(0);
    put_data_header(77);
    tt_want_int_op(pbio_wav_read_header(file_read, NULL, &format), ==, PBIO_SUCCESS);
    tt_want_int_op(format.channels, ==, 2);
    tt_want_int_op(format.sample_bytes, ==, 1);
    tt_want_int_op(format.sample_rate, ==, 44100);
    tt_want_int_op(format.data_offset, ==, 12 + 14 + 26 + 8);
    tt_want_int_op(format.data_size, ==, 77);

    // The extensible format is accepted.
    put_start();
    put_format(0xFFFE, 1, 8000, 16);
    put_data_header(4);
    tt_want_int_op(pbio_wav_read_header(file_read, NULL, &format), ==, PBIO_SUCCESS);
}

static void test_wav_header_rejects(void *env) {
    pbio_wav_format_t format;

    // Not a WAV file.
    file.size = 0;
    file.position = 0;
    put("RIFX", 4);
    put32(0);
    put("WAVE", 4);
    put_format(1, 1, 16000, 16);
    put_data_header(4);
    tt_want_int_op(pbio_wav_read_header(file_read, NULL, &format), ==, PBIO_ERROR_NOT_SUPPORTED);

    // Compressed (ADPCM).
    put_start();
    put_format(2, 1, 16000, 16);
    put_data_header(4);
    tt_want_int_op(pbio_wav_read_header(file_read, NULL, &format), ==, PBIO_ERROR_NOT_SUPPORTED);

    // 24 bit.
    put_start();
    put_format(1, 1, 16000, 24);
    put_data_header(4);
    tt_want_int_op(pbio_wav_read_header(file_read, NULL, &format), ==, PBIO_ERROR_NOT_SUPPORTED);

    // Too many channels.
    put_start();
    put_format(1, 6, 16000, 16);
    put_data_header(4);
    tt_want_int_op(pbio_wav_read_header(file_read, NULL, &format), ==, PBIO_ERROR_NOT_SUPPORTED);

    // Sample rate out of range.
    put_start();
    put_format(1, 1, 96000, 16);
    put_data_header(4);
    tt_want_int_op(pbio_wav_read_header(file_read, NULL, &format), ==, PBIO_ERROR_NOT_SUPPORTED);

    // Data without a format.
    put_start();
    put_data_header(4);
    tt_want_int_op(pbio_wav_read_header(file_read, NULL, &format), ==, PBIO_ERROR_NOT_SUPPORTED);

    // The file ends before the data.
    put_start();
    put_format(1, 1, 16000, 16);
    tt_want_int_op(pbio_wav_read_header(file_read, NULL, &format), ==, PBIO_ERROR_NOT_SUPPORTED);

    // A chunk that claims to be huge.
    put_start();
    put("LIST", 4);
    put32(0x7FFFFFFF);
    tt_want_int_op(pbio_wav_read_header(file_read, NULL, &format), ==, PBIO_ERROR_NOT_SUPPORTED);
}

static void test_wav_decode(void *env) {
    pbio_wav_decoder_t decoder;
    int16_t samples[16];

    // Mono 16 bit is passed on as it is.
    pbio_wav_format_t mono16 = { .sample_rate = 16000, .channels = 1, .sample_bytes = 2 };
    tt_want_int_op(pbio_wav_decoder_init(&decoder, &mono16), ==, 16000);
    static const uint8_t mono16_data[] = { 0x34, 0x12, 0x00, 0x80, 0xFF, 0x7F };
    tt_want_int_op(pbio_wav_decoder_decode(&decoder, mono16_data, sizeof(mono16_data), samples), ==, 3);
    tt_want_int_op(samples[0], ==, 0x1234);
    tt_want_int_op(samples[1], ==, -32768);
    tt_want_int_op(samples[2], ==, 32767);

    // 8 bit is unsigned with silence at 128.
    pbio_wav_format_t mono8 = { .sample_rate = 8000, .channels = 1, .sample_bytes = 1 };
    tt_want_int_op(pbio_wav_decoder_init(&decoder, &mono8), ==, 8000);
    static const uint8_t mono8_data[] = { 128, 0, 255, 129 };
    tt_want_int_op(pbio_wav_decoder_decode(&decoder, mono8_data, sizeof(mono8_data), samples), ==, 4);
    tt_want_int_op(samples[0], ==, 0);
    tt_want_int_op(samples[1], ==, -32768);
    tt_want_int_op(samples[2], ==, 127 * 256);
    tt_want_int_op(samples[3], ==, 256);

    // Stereo is mixed to mono.
    pbio_wav_format_t stereo16 = { .sample_rate = 16000, .channels = 2, .sample_bytes = 2 };
    tt_want_int_op(pbio_wav_decoder_init(&decoder, &stereo16), ==, 16000);
    static const uint8_t stereo16_data[] = { 0x00, 0x10, 0x00, 0x30, 0x00, 0xF0, 0x00, 0x10 };
    tt_want_int_op(pbio_wav_decoder_decode(&decoder, stereo16_data, sizeof(stereo16_data), samples), ==, 2);
    tt_want_int_op(samples[0], ==, 0x2000);
    tt_want_int_op(samples[1], ==, 0);

    // A rate above the maximum is reduced by averaging: 44100 Hz by three.
    pbio_wav_format_t fast = { .sample_rate = 44100, .channels = 1, .sample_bytes = 2 };
    tt_want_int_op(pbio_wav_decoder_init(&decoder, &fast), ==, 14700);
    static const uint8_t fast_data[] = {
        0x00, 0x01, 0x00, 0x02, 0x00, 0x03,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
        0x00, 0x7F,
    };
    tt_want_int_op(pbio_wav_decoder_decode(&decoder, fast_data, sizeof(fast_data), samples), ==, 2);
    tt_want_int_op(samples[0], ==, 0x0200);
    tt_want_int_op(samples[1], ==, 0x0100);
}

static void test_wav_decode_split(void *env) {
    // The result does not depend on how the data is cut into pieces, even
    // when a piece ends in the middle of a sample.
    pbio_wav_format_t format = { .sample_rate = 32000, .channels = 2, .sample_bytes = 2 };
    uint8_t data[64];
    for (uint32_t i = 0; i < sizeof(data); i++) {
        data[i] = i * 37 + 11;
    }

    pbio_wav_decoder_t decoder;
    int16_t expected[sizeof(data)];
    tt_want_int_op(pbio_wav_decoder_init(&decoder, &format), ==, 16000);
    uint32_t expected_count = pbio_wav_decoder_decode(&decoder, data, sizeof(data), expected);
    tt_want_int_op(expected_count, ==, sizeof(data) / 8);

    for (uint32_t piece = 1; piece < 12; piece++) {
        int16_t samples[sizeof(data)];
        uint32_t count = 0;
        pbio_wav_decoder_init(&decoder, &format);
        for (uint32_t position = 0; position < sizeof(data); position += piece) {
            uint32_t size = sizeof(data) - position < piece ? sizeof(data) - position : piece;
            count += pbio_wav_decoder_decode(&decoder, data + position, size, samples + count);
        }
        tt_want_int_op(count, ==, expected_count);
        tt_want_int_op(memcmp(samples, expected, expected_count * sizeof(int16_t)), ==, 0);
    }
}

struct testcase_t pbio_wav_tests[] = {
    PBIO_TEST(test_wav_header),
    PBIO_TEST(test_wav_header_rejects),
    PBIO_TEST(test_wav_decode),
    PBIO_TEST(test_wav_decode_split),
    END_OF_TESTCASES
};
