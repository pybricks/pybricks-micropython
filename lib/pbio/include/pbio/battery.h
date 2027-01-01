// SPDX-License-Identifier: MIT
// Copyright (c) 2021-2023 The Pybricks Authors

// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2021-2023 LEGO System A/S

/**
 * @addtogroup Battery pbio/battery: Battery functions
 *
 * Provides functions for accessing battery state.
 * @{
 */

#ifndef _PBIO_BATTERY_H_
#define _PBIO_BATTERY_H_

#include <stdint.h>

#include <pbdrv/battery.h>
#include <pbio/config.h>
#include <pbio/error.h>

/**
 * The value that corresponds to 100% duty cycle.
 */
#define PBIO_BATTERY_MAX_DUTY 1000

#if PBIO_CONFIG_BATTERY

/** @cond INTERNAL */
void pbio_battery_init(void);
/** @endcond */
int32_t pbio_battery_get_average_voltage(void);
int32_t pbio_battery_get_duty_from_voltage(int32_t voltage);
int32_t pbio_battery_get_voltage_from_duty(int32_t duty);
int32_t pbio_battery_get_voltage_from_duty_pct(int32_t duty);
int32_t pbio_battery_get_charge_from_voltage(int32_t voltage, pbdrv_battery_type_t type);

#else // PBIO_CONFIG_BATTERY

static inline void pbio_battery_init(void) {
}

static inline int32_t pbio_battery_get_average_voltage(void) {
    return 0;
}

static inline int32_t pbio_battery_get_duty_from_voltage(int32_t voltage) {
    return 0;
}

static inline int32_t pbio_battery_get_voltage_from_duty(int32_t duty) {
    return 0;
}

static inline int32_t pbio_battery_get_voltage_from_duty_pct(int32_t duty) {
    return 0;
}

static inline int32_t pbio_battery_get_charge_from_voltage(int32_t voltage, pbdrv_battery_type_t type) {
    return 0;
}

#endif // PBIO_CONFIG_BATTERY

#endif // _PBIO_BATTERY_H_

/** @} */
