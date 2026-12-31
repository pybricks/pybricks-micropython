// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

#include <pbdrv/button.h>
#include <pbio/button.h>
#include <pbsys/telemetry.h>

/**
 * Gets which buttons of the hub are pressed.
 *
 * A button counts as pressed if it is pressed by hand, by the
 * telemetry command, or both.
 *
 * @return                  Bitmask of pressed buttons.
 */
pbio_button_flags_t pbio_button_get_pressed(void) {
    return pbdrv_button_get_pressed() | pbsys_telemetry_get_pressed_buttons();
}
