// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

#include <pbdrv/button.h>
#include <pbio/button.h>

/**
 * Gets which buttons of the hub are pressed.
 *
 * @return                  Bitmask of pressed buttons.
 */
pbio_button_flags_t pbio_button_get_pressed(void) {
    return pbdrv_button_get_pressed();
}
