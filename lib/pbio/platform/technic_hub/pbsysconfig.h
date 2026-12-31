// SPDX-License-Identifier: MIT
// Copyright (c) 2020-2025 The Pybricks Authors

#include "pbdrvconfig.h"

#define PBSYS_CONFIG_FEATURE_BUILTIN_USER_PROGRAM_REPL             (1)
#define PBSYS_CONFIG_FEATURE_BUILTIN_USER_PROGRAM_PORT_VIEW        (1)
#define PBSYS_CONFIG_FEATURE_BUILTIN_USER_PROGRAM_IMU_CALIBRATION  (0)
#define PBSYS_CONFIG_FEATURE_PROGRAM_FORMAT_MULTI_MPY_V6           (1)
#define PBSYS_CONFIG_FEATURE_PROGRAM_FORMAT_MULTI_MPY_V6_3_NATIVE  (0)
#define PBSYS_CONFIG_BATTERY                        (1)
#define PBSYS_CONFIG_BATTERY_CHARGER                (0)
#define PBSYS_CONFIG_HMI                            (1)
#define PBSYS_CONFIG_HMI_STOP_BUTTON                (1 << 5) // center
#define PBSYS_CONFIG_HMI_PUP                        (1)
#define PBSYS_CONFIG_HMI_NUM_SLOTS                  (0)
#define PBSYS_CONFIG_HUB_LIGHT_MATRIX               (0)
#define PBSYS_CONFIG_HOST                           (1)
#define PBSYS_CONFIG_HOST_EVENT_OUT_SIZE            (20) // One BLE packet. Larger crashes cc2640, see driver.
#define PBSYS_CONFIG_HOST_EVENT_IN_SIZE             (PBDRV_CONFIG_BLUETOOTH_MAX_MTU_SIZE - 3)
#define PBSYS_CONFIG_HUB_TYPE_STR                   "Technic Hub"
#define PBSYS_CONFIG_MAIN                           (1)
#define PBSYS_CONFIG_STORAGE                        (1)
#define PBSYS_CONFIG_STORAGE_NUM_SLOTS              (1)
#define PBSYS_CONFIG_STORAGE_USER_DATA_SIZE         (128)
#define PBSYS_CONFIG_STATUS_LIGHT                   (1)
#define PBSYS_CONFIG_STATUS_LIGHT_BATTERY           (0)
#define PBSYS_CONFIG_STATUS_LIGHT_BLUETOOTH         (0)
#define PBSYS_CONFIG_STATUS_LIGHT_STATE_ANIMATIONS  (1)
#define PBSYS_CONFIG_STATUS_LIGHT_STATE_ANIMATIONS_HUE (240)
#define PBSYS_CONFIG_USER_PROGRAM                   (1)
#define PBSYS_CONFIG_TELEMETRY                      (1)
#define PBSYS_CONFIG_TELEMETRY_BUTTONS              (PBIO_BUTTON_CENTER)
#define PBSYS_CONFIG_PROGRAM_STOP                   (1)
