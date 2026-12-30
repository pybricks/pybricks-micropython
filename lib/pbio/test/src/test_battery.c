// SPDX-License-Identifier: MIT
// Copyright (c) 2022 The Pybricks Authors

#include <stdint.h>
#include <stdio.h>

#include <tinytest.h>
#include <tinytest_macros.h>

#include <pbdrv/battery.h>
#include <pbio/battery.h>
#include <test-pbio.h>

// pbdrv_battery_get_voltage_now() always returns this value
#define TEST_BATTERY_VOLTAGE 7200

static void test_battery_voltage_to_duty(void *env) {
    pbio_battery_init();
    tt_want_int_op(pbio_battery_get_duty_from_voltage(TEST_BATTERY_VOLTAGE), ==, PBIO_BATTERY_MAX_DUTY);
    tt_want_int_op(pbio_battery_get_duty_from_voltage(TEST_BATTERY_VOLTAGE + 1000), ==, PBIO_BATTERY_MAX_DUTY);
    tt_want_int_op(pbio_battery_get_duty_from_voltage(TEST_BATTERY_VOLTAGE / 2), ==, PBIO_BATTERY_MAX_DUTY / 2);
    tt_want_int_op(pbio_battery_get_duty_from_voltage(-TEST_BATTERY_VOLTAGE), ==, -PBIO_BATTERY_MAX_DUTY);
}

static void test_battery_voltage_from_duty(void *env) {
    pbio_battery_init();
    tt_want_int_op(pbio_battery_get_voltage_from_duty(PBIO_BATTERY_MAX_DUTY), ==, TEST_BATTERY_VOLTAGE);
    tt_want_int_op(pbio_battery_get_voltage_from_duty(PBIO_BATTERY_MAX_DUTY + 1000), ==, TEST_BATTERY_VOLTAGE);
    tt_want_int_op(pbio_battery_get_voltage_from_duty(PBIO_BATTERY_MAX_DUTY / 2), ==, TEST_BATTERY_VOLTAGE / 2);
    tt_want_int_op(pbio_battery_get_voltage_from_duty(-PBIO_BATTERY_MAX_DUTY), ==, -TEST_BATTERY_VOLTAGE);
}

static void test_battery_voltage_from_duty_pct(void *env) {
    pbio_battery_init();
    tt_want_int_op(pbio_battery_get_voltage_from_duty_pct(100), ==, TEST_BATTERY_VOLTAGE);
    tt_want_int_op(pbio_battery_get_voltage_from_duty_pct(150), ==, TEST_BATTERY_VOLTAGE);
    tt_want_int_op(pbio_battery_get_voltage_from_duty_pct(50), ==, TEST_BATTERY_VOLTAGE / 2);
    tt_want_int_op(pbio_battery_get_voltage_from_duty_pct(-100), ==, -TEST_BATTERY_VOLTAGE);
}

static void test_battery_charge_from_voltage(void *env) {
    const pbdrv_battery_type_t types[] = { PBDRV_BATTERY_TYPE_LIION, PBDRV_BATTERY_TYPE_ALKALINE };

    for (int i = 0; i < 2; i++) {
        // Stays in range and never goes down when voltage goes up.
        int32_t last = 0;
        for (int32_t voltage = 0; voltage < 12000; voltage += 10) {
            int32_t charge = pbio_battery_get_charge_from_voltage(voltage, types[i]);
            tt_want_int_op(charge, >=, last);
            tt_want_int_op(charge, <=, 100);
            last = charge;
        }
        tt_want_int_op(last, ==, 100);
    }

    tt_want_int_op(pbio_battery_get_charge_from_voltage(6800, PBDRV_BATTERY_TYPE_LIION), ==, 0);
    tt_want_int_op(pbio_battery_get_charge_from_voltage(7110, PBDRV_BATTERY_TYPE_LIION), ==, 32);
    tt_want_int_op(pbio_battery_get_charge_from_voltage(7260, PBDRV_BATTERY_TYPE_LIION), ==, 50);
    tt_want_int_op(pbio_battery_get_charge_from_voltage(8300, PBDRV_BATTERY_TYPE_LIION), ==, 100);
    tt_want_int_op(pbio_battery_get_charge_from_voltage(5400, PBDRV_BATTERY_TYPE_ALKALINE), ==, 0);
    tt_want_int_op(pbio_battery_get_charge_from_voltage(7200, PBDRV_BATTERY_TYPE_ALKALINE), ==, 50);
    // Same as alkaline when the type is not known.
    tt_want_int_op(pbio_battery_get_charge_from_voltage(7200, PBDRV_BATTERY_TYPE_UNKNOWN), ==, 50);
}

struct testcase_t pbio_battery_tests[] = {
    PBIO_TEST(test_battery_voltage_to_duty),
    PBIO_TEST(test_battery_voltage_from_duty),
    PBIO_TEST(test_battery_voltage_from_duty_pct),
    PBIO_TEST(test_battery_charge_from_voltage),
    END_OF_TESTCASES
};
