// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbio/error.h>
#include <pbio/extra_data.h>
#include <test-pbio.h>

#include <tinytest.h>
#include <tinytest_macros.h>

static uint8_t buf[256];

static void put32(uint8_t *p, uint32_t v) {
    memcpy(p, &v, 4);
}

// Header "PBXD", version, count, sizes. Blobs of 5 and 8 bytes.
static uint32_t make_two_blobs(uint32_t version, uint32_t count) {
    memset(buf, 0, sizeof(buf));
    memcpy(buf, "PBXD", 4);
    put32(buf + 4, version);
    put32(buf + 8, count);
    put32(buf + 12, 5);
    put32(buf + 16, 8);
    memcpy(buf + 20, "abcde", 5);
    memcpy(buf + 28, "12345678", 8);
    return 36;
}

static void test_extra_parse_ok(void *env) {
    uint32_t size = make_two_blobs(1, 2);
    pbio_extra_data_t x;
    tt_want_int_op(pbio_extra_data_parse(buf, sizeof(buf), &x), ==, PBIO_SUCCESS);
    tt_want_int_op(x.count, ==, 2);
    tt_want_int_op(x.offset[0], ==, 20);
    tt_want_int_op(x.size[0], ==, 5);
    tt_want_int_op(x.offset[1], ==, 28);
    tt_want_int_op(x.size[1], ==, 8);
    tt_want_int_op(x.total, ==, size);
}

static void test_extra_parse_rejects(void *env) {
    pbio_extra_data_t x;

    make_two_blobs(1, 2);
    buf[0] = 'X';
    tt_want_int_op(pbio_extra_data_parse(buf, sizeof(buf), &x), ==, PBIO_ERROR_INVALID_ARG);

    make_two_blobs(2, 2);
    tt_want_int_op(pbio_extra_data_parse(buf, sizeof(buf), &x), ==, PBIO_ERROR_INVALID_ARG);

    make_two_blobs(1, 0);
    tt_want_int_op(pbio_extra_data_parse(buf, sizeof(buf), &x), ==, PBIO_ERROR_INVALID_ARG);

    make_two_blobs(1, 9);
    tt_want_int_op(pbio_extra_data_parse(buf, sizeof(buf), &x), ==, PBIO_ERROR_INVALID_ARG);

    // Total larger than the buffer.
    make_two_blobs(1, 2);
    tt_want_int_op(pbio_extra_data_parse(buf, 30, &x), ==, PBIO_ERROR_INVALID_ARG);
}

static void test_extra_parse_erased_flash(void *env) {
    pbio_extra_data_t x;
    memset(buf, 0xff, sizeof(buf));
    tt_want_int_op(pbio_extra_data_parse(buf, sizeof(buf), &x), ==, PBIO_ERROR_INVALID_ARG);
}

struct testcase_t pbio_extra_data_tests[] = {
    PBIO_TEST(test_extra_parse_ok),
    PBIO_TEST(test_extra_parse_rejects),
    PBIO_TEST(test_extra_parse_erased_flash),
    END_OF_TESTCASES
};
