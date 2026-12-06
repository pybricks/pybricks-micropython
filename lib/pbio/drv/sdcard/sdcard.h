// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

// SD card drivers

#ifndef _INTERNAL_PBDRV_SDCARD_H_
#define _INTERNAL_PBDRV_SDCARD_H_

#include <pbdrv/config.h>

#if PBDRV_CONFIG_SDCARD

/** Initializes the SD card driver. */
void pbdrv_sdcard_init(void);

#else // PBDRV_CONFIG_SDCARD

#define pbdrv_sdcard_init()

#endif // PBDRV_CONFIG_SDCARD

#endif // _INTERNAL_PBDRV_SDCARD_H_
