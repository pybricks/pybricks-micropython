// SPDX-License-Identifier: MIT
// Copyright (c) 2022-2023 The Pybricks Authors

#define PBSYS_CONFIG_FEATURE_BUILTIN_USER_PROGRAM_REPL             (1)
#define PBSYS_CONFIG_FEATURE_BUILTIN_USER_PROGRAM_PORT_VIEW        (1)
#define PBSYS_CONFIG_FEATURE_BUILTIN_USER_PROGRAM_IMU_CALIBRATION  (0)
#define PBSYS_CONFIG_FEATURE_BUILTIN_USER_PROGRAM_EV3_APPS         (1)
#define PBSYS_CONFIG_FEATURE_PROGRAM_FORMAT_MULTI_MPY_V6           (1)
#define PBSYS_CONFIG_FEATURE_PROGRAM_FORMAT_MULTI_MPY_V6_3_NATIVE  (0)

#define PBSYS_CONFIG_BATTERY                        (1)
#define PBSYS_CONFIG_BATTERY_CHARGER                (0)
#define PBSYS_CONFIG_HOST                           (1)
#define PBSYS_CONFIG_HOST_EVENT_OUT_SIZE            (512)
#define PBSYS_CONFIG_HUB_TYPE_STR                   "Virtual Hub"
#define PBSYS_CONFIG_HMI                            (1)
#define PBSYS_CONFIG_HMI_STOP_BUTTON                (1 << 7) // center
#define PBSYS_CONFIG_HMI_VIRTUAL                    (1)
#ifndef PBDRV_CONFIG_RUN_ON_CI
#define PBSYS_CONFIG_HMI_LCD_UI_EV3                 (1)
#endif // PBDRV_CONFIG_RUN_ON_CI
#define PBSYS_CONFIG_HMI_NUM_SLOTS                  (4)
#define PBSYS_CONFIG_HUB_LIGHT_MATRIX               (0)
#define PBSYS_CONFIG_MAIN                           (1)
#define PBSYS_CONFIG_STORAGE                        (1)
#define PBSYS_CONFIG_STORAGE_NUM_SLOTS              (PBSYS_CONFIG_HMI_NUM_SLOTS)
#define PBSYS_CONFIG_STORAGE_USER_DATA_SIZE         (512)
#define PBSYS_CONFIG_STATUS_LIGHT                   (0)
#define PBSYS_CONFIG_STATUS_LIGHT_BATTERY           (0)
#define PBSYS_CONFIG_STATUS_LIGHT_BLUETOOTH         (0)
#define PBSYS_CONFIG_STATUS_LIGHT_STATE_ANIMATIONS  (0)
#define PBSYS_CONFIG_STATUS_LIGHT_STATE_ANIMATIONS_HUE (240)
#define PBSYS_CONFIG_TELEMETRY                      (1)
#define PBSYS_CONFIG_TELEMETRY_BUTTONS              (PBIO_BUTTON_DOWN | PBIO_BUTTON_LEFT | PBIO_BUTTON_CENTER | PBIO_BUTTON_RIGHT | PBIO_BUTTON_LEFT_UP | PBIO_BUTTON_UP)
#define PBSYS_CONFIG_USER_PROGRAM                   (0)
#define PBSYS_CONFIG_PROGRAM_STOP                   (1)
