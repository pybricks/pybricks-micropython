// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

#include <stdbool.h>
#include <stdio.h>

#include <tinytest.h>
#include <tinytest_macros.h>

#include <test-pbio.h>

#include "../../sys/hmi_lcd_ui.h"

static void test_page_start(void *env) {
    tt_want_int_op(pbsys_hmi_lcd_ui_page_start(0, 4), ==, 0);
    tt_want_int_op(pbsys_hmi_lcd_ui_page_start(3, 4), ==, 0);
    tt_want_int_op(pbsys_hmi_lcd_ui_page_start(4, 4), ==, 4);
    tt_want_int_op(pbsys_hmi_lcd_ui_page_start(7, 4), ==, 4);
    tt_want_int_op(pbsys_hmi_lcd_ui_page_start(8, 4), ==, 8);
}

static void test_page_count(void *env) {
    tt_want_int_op(pbsys_hmi_lcd_ui_page_count(0, 4), ==, 1);
    tt_want_int_op(pbsys_hmi_lcd_ui_page_count(4, 4), ==, 1);
    tt_want_int_op(pbsys_hmi_lcd_ui_page_count(5, 4), ==, 2);
    tt_want_int_op(pbsys_hmi_lcd_ui_page_count(8, 4), ==, 2);
    tt_want_int_op(pbsys_hmi_lcd_ui_page_count(9, 4), ==, 3);
    tt_want_int_op(PBSYS_HMI_LCD_UI_ENTRIES_PER_PAGE, ==, 4);
}

struct testcase_t pbsys_hmi_paging_tests[] = {
    PBIO_TEST(test_page_start),
    PBIO_TEST(test_page_count),
    END_OF_TESTCASES
};
