// SPDX-License-Identifier: MIT
// Copyright (c) 2018-2026 The Pybricks Authors

// Provides Human Machine Interface (HMI) between hub and user for systems
// with directional buttons and a display.

#include <pbsys/config.h>

#if PBSYS_CONFIG_HMI_LCD

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <pbdrv/bluetooth.h>
#include <pbdrv/display.h>
#include <pbio/serial.h>

#include <pbio/busy_count.h>
#include <pbio/button.h>
#include <pbio/image.h>
#include <pbio/os.h>
#include <pbsys/hmi.h>
#include <pbsys/host.h>
#include <pbsys/light.h>
#include <pbsys/main.h>
#include <pbsys/status.h>
#include <pbsys/storage_settings.h>
#include <pbsys/storage.h>

#include "storage.h"
#include "hmi_lcd_ui.h"
#include <pbsys/audio.h>


#define DEBUG 0

#if DEBUG
#include <pbio/debug.h>
#define DEBUG_PRINT pbio_debug
#else
#define DEBUG_PRINT(...)
#endif

static void pbsys_hmi_host_update_indications(void) {
    if (pbio_serial_connection_is_active(PBSYS_HOST_TRANSPORT_TYPE_USB)) {
        pbsys_status_set(PBIO_PYBRICKS_STATUS_USB_HOST_CONNECTED);
    } else {
        pbsys_status_clear(PBIO_PYBRICKS_STATUS_USB_HOST_CONNECTED);
    }
}

static bool pbsys_hmi_handle_connection_change;

/**
 * Called from the USB and Bluetooth driver if a host connection state changes.
 */
void pbsys_hmi_connection_changed_handler(void) {
    DEBUG_PRINT("A host connected or disconnected.\n");
    pbsys_hmi_handle_connection_change = true;
    pbsys_hmi_host_update_indications();
}


void pbsys_hmi_init(void) {
}

void pbsys_hmi_deinit(void) {

    pbsys_status_clear(PBIO_PYBRICKS_STATUS_USB_HOST_CONNECTED);

    // Start shutdown animation and wait for completion.
    static pbio_os_process_t shutdown_animation_process;
    pbio_busy_count_up();
    pbio_os_process_start(&shutdown_animation_process, pbsys_hmi_lcd_ui_closing_credits, NULL);
}

void pbsys_hmi_stop_animation(void) {
    pbsys_hmi_lcd_ui_run_animation_stop();
}

static pbio_error_t run_ui(pbio_os_state_t *state, pbio_os_timer_t *timer) {

    static pbio_os_timer_t refresh_timer;

    PBIO_OS_ASYNC_BEGIN(state);

    pbsys_hmi_lcd_ui_initialize();

    for (;;) {

        DEBUG_PRINT("Start HMI loop\n");

        pbio_os_timer_reset(timer);
        pbsys_hmi_host_update_indications();

        pbsys_hmi_lcd_ui_draw();

        // Buttons could be pressed at the end of the user program, so wait for
        // a release and then a new press, or until we have to exit early.
        DEBUG_PRINT("Waiting for initial button release.\n");
        PBIO_OS_AWAIT_WHILE(state, ({
            if (pbsys_status_test(PBIO_PYBRICKS_STATUS_SHUTDOWN_REQUEST)) {
                return PBIO_ERROR_CANCELED;
            }
            pbdrv_button_get_pressed();
        }));

        DEBUG_PRINT("Start waiting for input.\n");
        // Wait on a button, external program start, or connection change. Stop
        // waiting on timeout or shutdown.
        PBIO_OS_AWAIT_UNTIL(state, ({
            // Shutdown may be requested by a background process such as critical
            // battery or holding the power button.
            if (pbsys_status_test(PBIO_PYBRICKS_STATUS_SHUTDOWN_REQUEST)) {
                return PBIO_ERROR_CANCELED;
            }

            // Exit on timeout except while connected to host.
            if (pbsys_host_is_connected()) {
                pbio_os_timer_reset(timer);
            } else if (pbio_os_timer_is_expired(timer)) {
                return PBIO_ERROR_TIMEDOUT;
            }

            // Wait for button press, external program start, or connection change.
            pbdrv_button_get_pressed() ||
            pbsys_main_program_start_is_requested() ||
            pbio_os_timer_is_expired(&refresh_timer) ||
            pbsys_hmi_handle_connection_change;
        }));

        // On setting or closing a connection, start from a clean slate.
        if (pbsys_hmi_handle_connection_change) {
            pbsys_hmi_handle_connection_change = false;
            continue;
        }

        // External progran request takes precedence over buttons.
        if (pbsys_main_program_start_is_requested()) {
            DEBUG_PRINT("Start program from Pybricks Code.\n");
            break;
        }

        // Update UI state for buttons.
        uint8_t payload;
        pbsys_hmi_lcd_ui_action_t action = pbsys_hmi_lcd_ui_handle_button(pbdrv_button_get_pressed(), &payload);
        pbio_os_timer_set(&refresh_timer, action == PBSYS_HMI_LCD_UI_ACTION_REFRESH_SOON ? 40 : INT32_MAX);

        if (action == PBSYS_HMI_LCD_UI_ACTION_SET_SLOT) {
            pbsys_status_set_selected_slot(payload);
            continue;
        }

        if (action == PBSYS_HMI_LCD_UI_ACTION_SHUTDOWN) {
            return PBIO_ERROR_CANCELED;
        }

        if (action == PBSYS_HMI_LCD_UI_ACTION_RUN_PROGRAM) {
            pbio_error_t err = pbsys_main_program_request_start(payload, PBSYS_MAIN_PROGRAM_START_REQUEST_TYPE_HUB_UI);
            if (err != PBIO_SUCCESS) {
                DEBUG_PRINT("Requested program not available.\n");
                pbsys_hmi_lcd_ui_handle_error(err);
                continue;
            }

            // Exit HMI loop if valid program selected.
            DEBUG_PRINT("Start program with button\n");
            break;
        }
    }

    // A program is about to start: stop sound played from the audio tab.
    pbsys_audio_stop();

    // A program is about to start, so stop scanning and pairing if we were
    // doing that. Established connections are kept.
    pbdrv_bluetooth_inquiry_stop();
    pbdrv_bluetooth_classic_hid_pair_cancel();
    pbdrv_bluetooth_classic_host_set_discoverable(false);

    // Wait for all buttons to be released so the user doesn't accidentally
    // push their robot off course.
    DEBUG_PRINT("Waiting for final button release.\n");
    PBIO_OS_AWAIT_WHILE(state, ({
        if (pbsys_status_test(PBIO_PYBRICKS_STATUS_SHUTDOWN_REQUEST)) {
            return PBIO_ERROR_CANCELED;
        }
        pbdrv_button_get_pressed();
    }));

    // Start light or display animations.
    #if PBIO_CONFIG_LIGHT
    pbio_color_light_start_breathe_animation(pbsys_status_light_main, PBSYS_CONFIG_STATUS_LIGHT_STATE_ANIMATIONS_HUE);
    #endif

    pbsys_hmi_lcd_ui_run_animation_start();

    PBIO_OS_ASYNC_END(PBIO_SUCCESS);
}

/**
 * Drives all processes while we wait for user input. This completes when a
 * user program request is made using the buttons or by a connected host.
 *
 * @return  Error code.
 *          ::PBIO_SUCCESS when a program is selected.
 *          ::PBIO_ERROR_CANCELED when selection was cancelled by shutdown request.
 *          ::PBIO_ERROR_TIMEDOUT when there was no user interaction for a long time.
 */
pbio_error_t pbsys_hmi_await_program_selection(void) {

    pbio_os_timer_t idle_timer;
    pbio_os_timer_set(&idle_timer, PBSYS_CONFIG_HMI_IDLE_TIMEOUT_MS);

    pbio_os_state_t state = 0;

    pbio_error_t err;
    while ((err = run_ui(&state, &idle_timer)) == PBIO_ERROR_AGAIN) {
        // run all processes and wait for next event.
        pbio_os_run_processes_and_wait_for_event();
    }
    DEBUG_PRINT("Finished program selection with status: %d\n", err);
    return err;
}

#endif // PBSYS_CONFIG_HMI_LCD
