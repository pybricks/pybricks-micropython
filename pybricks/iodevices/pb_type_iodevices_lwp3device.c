// SPDX-License-Identifier: MIT
// Copyright (c) 2021-2024 The Pybricks Authors

#include "py/mpconfig.h"

// The file name matches pybricks.iodevices.LWP3Device, but this file also
// implements Remote and the other LWP3 hub classes, which are in
// pybricks.pupdevices. So it is needed by either module.
#if PYBRICKS_PY_IODEVICES_LWP3_DEVICE || PYBRICKS_PY_PUPDEVICES

#include <stdint.h>
#include <string.h>

#include <pbdrv/bluetooth.h>
#include <pbio/bluetooth.h>

#include <pbio/color.h>
#include <pbio/color_map.h>
#include <pbio/int_math.h>
#include <pbio/error.h>
#include <pbio/util.h>
#include <pbsys/config.h>
#include <pbsys/status.h>
#include <pbsys/storage_settings.h>

#include <pybricks/common.h>
#include <pybricks/parameters.h>
#include <pybricks/tools.h>
#include <pybricks/tools/pb_type_async.h>
#include <pybricks/util_mp/pb_kwarg_helper.h>
#include <pybricks/util_mp/pb_obj_helper.h>
#include <pybricks/util_pb/pb_color_map.h>
#include <pybricks/util_pb/pb_error.h>

#include "py/mphal.h"
#include "py/runtime.h"
#include "py/obj.h"
#include "py/mperrno.h"

#define LWP3_HEADER_SIZE 3

// MTU is assumed to be 23, not the actual negotiated MTU.
// A overhead of 3 yields a max message size of 20 (=23-3)
#define LWP3_MAX_MESSAGE_SIZE (23 - LWP3_HEADER_SIZE)

enum {
    REMOTE_PORT_LEFT_BUTTONS    = 0,
    REMOTE_PORT_RIGHT_BUTTONS   = 1,
    REMOTE_PORT_STATUS_LIGHT    = 52,
    // NB: items below included for completeness - don't seem to work
    // use hub properties instead
    REMOTE_PORT_BATTERY_VOLTAGE = 59,
    REMOTE_PORT_RSSI            = 60,
};

enum {
    REMOTE_BUTTONS_MODE_RCKEY   = 0,
    REMOTE_BUTTONS_MODE_KEYA    = 1,
    REMOTE_BUTTONS_MODE_KEYR    = 2,
    REMOTE_BUTTONS_MODE_KEYD    = 3,
    REMOTE_BUTTONS_MODE_KEYSD   = 4,
};

enum {
    STATUS_LIGHT_MODE_COL_0     = 0,
    STATUS_LIGHT_MODE_RGB_0     = 1,
};

/**
 * LEGO Wireless Protocol v3 Hub Service UUID.
 *
 * 00001623-1212-EFDE-1623-785FEABCD123
 */
static const uint8_t lwp3_hub_service_uuid[] = {
    0x00, 0x00, 0x16, 0x23, 0x12, 0x12, 0xEF, 0xDE,
    0x16, 0x23, 0x78, 0x5F, 0xEA, 0xBC, 0xD1, 0x23,
};

/**
 * LEGO Wireless Protocol v3 Hub Characteristic UUID.
 *
 * 00001624-1212-EFDE-1623-785FEABCD123
 */
static const uint8_t lwp3_uuid128[] = {
    0x00, 0x00, 0x16, 0x24, 0x12, 0x12, 0xEF, 0xDE,
    0x16, 0x23, 0x78, 0x5F, 0xEA, 0xBC, 0xD1, 0x23,
};

typedef struct {
    mp_obj_base_t base;
    /**
     * The peripheral instance associated with this MicroPython object.
     */
    pbio_bluetooth_peripheral_t *peripheral;
    /**
     * The discovered LWP3 characteristic handle.
     */
    uint16_t lwp3_char_handle;
    /**
     * Async iterable state.
     */
    pb_type_async_t *iter;
    /**
     * Additional optional state that can be used by connection threads.
     */
    pbio_os_state_t sub_state;
    /**
     * Buttons object (property of Remote class).
     */
    mp_obj_t buttons;
    /**
     * Colors to detect (property of Mario class). Not a port instance like
     * other sensors, since this device is not attached to a port.
     */
    pbio_color_map_t color_map;
    /**
     * Light object (property of Remote class).
     */
    mp_obj_t light;
    /**
     * Application specific data, like cached button state, populated by notifications.
     */
    uint8_t data[8];
    /**
     * Routine to run after establishing a connection (e.g. subscribing to ports).
     */
    pbio_os_process_func_t post_connect_setup_func;
    // Null-terminated name used to filter advertisements and responses.
    // Also used as the name of the device when setting the name, since this
    // is not updated in the driver until the next time it connects.
    char name[LWP3_MAX_HUB_PROPERTY_NAME_SIZE + 1];
    /**
     * Scan and connect configuration.
     */
    pbio_bluetooth_peripheral_connect_config_t scan_config;
    /**
     * The hub kind to filter advertisements for.
     */
    lwp3_hub_kind_t hub_kind;
    /**
     * General purpose timer.
     */
    pbio_os_timer_t timer;
    /**
     * Maximum number of stored notifications.
     */
    uint8_t noti_num;
    /**
     * Index to read (the oldest data).
     */
    uint8_t noti_idx_read;
    /**
     * Index to write (next free slot).
     */
    uint8_t noti_idx_write;
    /**
     * The buffer is full, next write will override oldest data.
     */
    bool noti_data_full;
    /**
     * Variable length buffer holding multiple LWP3 notifications.
     */
    uint8_t notification_buffer[];
} pb_type_lwp3device_obj_t;

static bool pb_type_lwp3device_advertisement_matches(void *user, const uint8_t *data, uint8_t length) {

    pb_type_lwp3device_obj_t *self = user;
    if (!self) {
        return false;
    }

    // Whether this looks like a LWP3 advertisement of the correct hub kind.
    return
        data[3] == 17 /* length */
        && (data[4] == PBIO_BLUETOOTH_AD_DATA_TYPE_128_BIT_SERV_UUID_COMPLETE_LIST
            || data[4] == PBIO_BLUETOOTH_AD_DATA_TYPE_128_BIT_SERV_UUID_INCOMPLETE_LIST)
        && pbio_uuid128_reverse_compare(&data[5], lwp3_hub_service_uuid)
        && data[26] == self->hub_kind;
}

static bool pb_type_lwp3device_advertisement_response_matches(void *user, const uint8_t *data, uint8_t length) {

    pb_type_lwp3device_obj_t *self = user;
    if (!self) {
        return false;
    }

    // Pass if no name filter specified or the given name matches, checking only up to provided name length.
    return self->name[0] == '\0' || strncmp((const char *)&data[2], self->name, strlen(self->name)) == 0;
}

static mp_obj_t wait_or_await_operation(mp_obj_t self_in) {

    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);

    pb_type_async_t config = {
        .iter_once = pbio_bluetooth_await_peripheral_command,
        // Using the driver function without a wrapper, so should pass its
        // context parameter (the peripheral) as the parent object.
        .parent_obj = self->peripheral,
    };
    return pb_type_async_wait_or_await(&config, &self->iter, true);
}

static mp_obj_t pb_type_lwp3device_close(mp_obj_t self_in) {
    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);
    // Disables notification handler from accessing allocated memory.
    pbio_bluetooth_peripheral_release(self->peripheral, self);
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_1(pb_type_lwp3device_close_obj, pb_type_lwp3device_close);

static pbio_error_t pb_type_lwp3device_connect_thread(pbio_os_state_t *state, mp_obj_t parent_obj) {

    pbio_os_state_t unused;

    pbio_error_t err;

    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(parent_obj);

    PBIO_OS_ASYNC_BEGIN(state);

    // Get available peripheral instance.
    pb_assert(pbio_bluetooth_peripheral_get_available(&self->peripheral, self));

    // Initiate scan and connect with timeout.
    pb_assert(pbio_bluetooth_peripheral_scan_and_connect(self->peripheral, &self->scan_config));
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    if (err != PBIO_SUCCESS) {
        // Not successful, release peripheral.
        pb_type_lwp3device_close(parent_obj);
        return err;
    }

    // Copy the name so we can read it back later, and override locally.
    memcpy(self->name, pbio_bluetooth_peripheral_get_name(self->peripheral), sizeof(self->name));

    // Discover common lwp3 characteristic.
    pbio_bluetooth_peripheral_char_discovery_t pb_type_lwp3device_char = {
        .properties = 0x001c, // Notify, Write Without Response, Write
        .uuid128 = lwp3_uuid128,
        .request_notification = true,
    };
    pb_assert(pbio_bluetooth_peripheral_discover_characteristic(self->peripheral, &pb_type_lwp3device_char));
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    self->lwp3_char_handle = pbio_bluetooth_peripheral_discover_characteristic_get_result(self->peripheral);
    if (err != PBIO_SUCCESS) {
        goto disconnect;
    }

    // Post connection commands such as configuring port subscriptions.
    if (self->post_connect_setup_func) {
        PBIO_OS_AWAIT(state, &self->sub_state, err = self->post_connect_setup_func(&self->sub_state, parent_obj));
        if (err != PBIO_SUCCESS) {
            goto disconnect;
        }
    }

    return PBIO_SUCCESS;

disconnect:
    pb_type_lwp3device_close(parent_obj);
    pb_assert(pbio_bluetooth_peripheral_disconnect(self->peripheral));
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    pb_assert(err);
    PBIO_OS_ASYNC_END(PBIO_ERROR_IO);
}

/**
 * Sets the name filter and timeout to use for connect and reconnect.
 */
static void pb_type_lwp3device_set_name_filter_and_timeout(pb_type_lwp3device_obj_t *self, mp_obj_t name_in, mp_obj_t timeout_in) {
    if (name_in == mp_const_none) {
        self->name[0] = '\0';
    } else {
        // Guaranteed to be zero-terminated when using this getter.
        const char *name = mp_obj_str_get_str(name_in);
        size_t len = strlen(name);
        if (len > sizeof(self->name) - 1) {
            mp_raise_ValueError(MP_ERROR_TEXT("Name too long"));
        }
        strncpy(self->name, name, sizeof(self->name));
    }

    // Internally uses 0 for indefinite or positive value for finite.
    self->scan_config.timeout = timeout_in == mp_const_none ? 0 : pb_obj_get_positive_int(timeout_in) + 1;
}

static mp_obj_t pb_type_lwp3device_connect(mp_obj_t self_in) {
    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);
    pb_type_async_t config = {
        .iter_once = pb_type_lwp3device_connect_thread,
        .parent_obj = self_in,
    };
    return pb_type_async_wait_or_await(&config, &self->iter, true);
}
static MP_DEFINE_CONST_FUN_OBJ_1(pb_type_lwp3device_connect_obj, pb_type_lwp3device_connect);

static mp_obj_t pb_type_lwp3device_disconnect(mp_obj_t self_in) {
    // Needed to release claim on allocated data so we can make a new
    // connection later.
    pb_type_lwp3device_close(self_in);
    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);
    pb_assert(pbio_bluetooth_peripheral_disconnect(self->peripheral));
    return wait_or_await_operation(self_in);
}
static MP_DEFINE_CONST_FUN_OBJ_1(pb_type_lwp3device_disconnect_obj, pb_type_lwp3device_disconnect);

static void pb_type_lwp3device_intialize_connection(mp_obj_t self_in, mp_obj_t connect_in) {
    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);

    bool want_connection = mp_obj_is_true(connect_in);

    // Clear data before reconnecting.
    memset(self->data, 0, sizeof(self->data));

    // Clear past notifications (for generic LWP3 class).
    memset(self->notification_buffer, 0, LWP3_MAX_MESSAGE_SIZE * self->noti_num);
    self->noti_idx_read = 0;
    self->noti_idx_write = 0;
    self->noti_data_full = false;

    // Attempt to re-use existing connection.
    self->peripheral = NULL;
    pbio_error_t err = pbio_bluetooth_peripheral_get_connected(&self->peripheral, self, &self->scan_config);

    // If we aren't already connected, do so now if requested.
    if (err == PBIO_ERROR_NO_DEV && want_connection) {
        pb_type_lwp3device_connect(self_in);
    }
    // If being connected now is not desired, disconnect.
    else if (err == PBIO_SUCCESS && !want_connection) {
        pb_type_lwp3device_disconnect(self_in);
    }

    // If we have reconnected virtually, we're skipping the discovery phase,
    // so use the result from last time.
    if (pbdrv_bluetooth_peripheral_is_connected(self->peripheral)) {
        self->lwp3_char_handle = pbio_bluetooth_peripheral_discover_characteristic_get_result(self->peripheral);
    }
}

static mp_obj_t pb_type_lwp3device_name(size_t n_args, const mp_obj_t *args) {

    mp_obj_t self_in = args[0];
    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);

    if (n_args == 2) {
        size_t len;
        const char *name = mp_obj_str_get_data(args[1], &len);

        if (len == 0 || len > LWP3_MAX_HUB_PROPERTY_NAME_SIZE) {
            mp_raise_ValueError(MP_ERROR_TEXT("bad name length"));
        }

        struct {
            uint8_t length;
            uint8_t hub;
            uint8_t type;
            uint8_t property;
            uint8_t operation;
            char payload[LWP3_MAX_HUB_PROPERTY_NAME_SIZE];
        } __attribute__((packed)) msg;

        msg.length = sizeof(msg) - sizeof(msg.payload) + len;
        msg.hub = 0;
        msg.type = LWP3_MSG_TYPE_HUB_PROPERTIES;
        msg.property = LWP3_HUB_PROPERTY_NAME;
        msg.operation = LWP3_HUB_PROPERTY_OP_SET;
        memcpy(msg.payload, name, len);

        // assuming write was successful instead of reading back from the handset
        memcpy(self->name, name, len);
        self->name[len] = 0;

        pb_assert(pbio_bluetooth_peripheral_write_characteristic(
            self->peripheral, self->lwp3_char_handle,
            (const uint8_t *)&msg, msg.length));
        return wait_or_await_operation(self_in);
    }

    if (!pbdrv_bluetooth_peripheral_is_connected(self->peripheral)) {
        pb_assert(PBIO_ERROR_NO_DEV);
    }

    return mp_obj_new_str(self->name, strlen(self->name));
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(pb_type_lwp3device_name_obj, 1, 2, pb_type_lwp3device_name);

#if PYBRICKS_PY_PUPDEVICES_REMOTE

// -----------------------------------------------------------------------------
// pybricks.pupdevices.Remote (special case of LWP3).
// -----------------------------------------------------------------------------

static void pb_type_remote_handle_notification(void *user, const uint8_t *value, uint32_t size) {
    pb_type_lwp3device_obj_t *self = user;
    if (!self) {
        return;
    }
    if (value[0] == 5 && value[2] == LWP3_MSG_TYPE_HW_NET_CMDS && value[3] == LWP3_HW_NET_CMD_CONNECTION_REQ) {
        // This message is meant for something else, but contains the center button state
        self->data[6] = value[4];
    } else if (value[0] == 7 && value[2] == LWP3_MSG_TYPE_PORT_VALUE) {
        // This assumes that the handset button ports have already been set to mode KEYSD
        if (value[3] == REMOTE_PORT_LEFT_BUTTONS) {
            memcpy(&self->data[0], &value[4], 3);
        } else if (value[3] == REMOTE_PORT_RIGHT_BUTTONS) {
            memcpy(&self->data[3], &value[4], 3);
        }
    }
}

mp_obj_t pb_type_remote_button_pressed(mp_obj_t self_in) {
    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);

    if (!pbdrv_bluetooth_peripheral_is_connected(self->peripheral)) {
        pb_assert(PBIO_ERROR_NO_DEV);
    }

    mp_obj_t pressed[7];
    size_t num = 0;

    if (self->data[0]) {
        pressed[num++] = pb_type_button_new(MP_QSTR_LEFT_PLUS);
    }
    if (self->data[1]) {
        pressed[num++] = pb_type_button_new(MP_QSTR_LEFT);
    }
    if (self->data[2]) {
        pressed[num++] = pb_type_button_new(MP_QSTR_LEFT_MINUS);
    }
    if (self->data[3]) {
        pressed[num++] = pb_type_button_new(MP_QSTR_RIGHT_PLUS);
    }
    if (self->data[4]) {
        pressed[num++] = pb_type_button_new(MP_QSTR_RIGHT);
    }
    if (self->data[5]) {
        pressed[num++] = pb_type_button_new(MP_QSTR_RIGHT_MINUS);
    }
    if (self->data[6]) {
        pressed[num++] = pb_type_button_new(MP_QSTR_CENTER);
    }

    #if MICROPY_PY_BUILTINS_SET
    return mp_obj_new_set(num, pressed);
    #else
    return mp_obj_new_tuple(num, pressed);
    #endif
}

static pbio_error_t pb_type_remote_write_light_msg(mp_obj_t self_in, pbio_color_t hsv) {

    struct {
        uint8_t length;
        uint8_t hub;
        uint8_t type;
        uint8_t port;
        uint8_t startup : 4;
        uint8_t completion : 4;
        uint8_t cmd;
        uint8_t mode;
        uint8_t payload[3];
    } __attribute__((packed)) msg = {
        .length = 10,
        .type = LWP3_MSG_TYPE_OUT_PORT_CMD,
        .port = REMOTE_PORT_STATUS_LIGHT,
        .startup = LWP3_STARTUP_BUFFER,
        .completion = LWP3_COMPLETION_NO_ACTION,
        .cmd = LWP3_OUTPUT_CMD_WRITE_DIRECT_MODE_DATA,
        .mode = STATUS_LIGHT_MODE_RGB_0,
    };

    pbio_color_rgb_t rgb;
    pbio_color_to_rgb(hsv, &rgb);

    // The red LED on the handset is weak, so we have to reduce green and blue
    // to get the colors right.
    msg.payload[0] = rgb.r;
    msg.payload[1] = rgb.g * 3 / 8;
    msg.payload[2] = rgb.b * 3 / 8;

    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);

    return pbio_bluetooth_peripheral_write_characteristic(self->peripheral, self->lwp3_char_handle, (const uint8_t *)&msg, sizeof(msg));
}

static mp_obj_t pb_type_remote_light_on(mp_obj_t self_in, pbio_color_t hsv) {
    pb_assert(pb_type_remote_write_light_msg(self_in, hsv));
    return wait_or_await_operation(self_in);
}

static pbio_error_t pb_type_remote_post_connect(pbio_os_state_t *state, mp_obj_t parent_obj) {

    pbio_os_state_t unused;

    pbio_error_t err;

    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(parent_obj);

    PBIO_OS_ASYNC_BEGIN(state);

    static struct {
        uint8_t length;
        uint8_t hub;
        uint8_t type;
        uint8_t port;
        uint8_t mode;
        uint32_t delta_interval;
        uint8_t enable_notifications;
    } __attribute__((packed)) msg = {
        .length = 10,
        .hub = 0,
        .type = LWP3_MSG_TYPE_PORT_MODE_SETUP,
        .delta_interval = 1,
    };

    // set mode for left buttons
    msg.port = REMOTE_PORT_LEFT_BUTTONS;
    msg.mode = REMOTE_BUTTONS_MODE_KEYSD;
    msg.enable_notifications = 1;

    err = pbio_bluetooth_peripheral_write_characteristic(self->peripheral, self->lwp3_char_handle, (const uint8_t *)&msg, sizeof(msg));
    if (err != PBIO_SUCCESS) {
        return err;
    }
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    if (err != PBIO_SUCCESS) {
        return err;
    }

    // set mode for right buttons
    msg.port = REMOTE_PORT_RIGHT_BUTTONS;

    err = pbio_bluetooth_peripheral_write_characteristic(self->peripheral, self->lwp3_char_handle, (const uint8_t *)&msg, sizeof(msg));
    if (err != PBIO_SUCCESS) {
        return err;
    }
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    if (err != PBIO_SUCCESS) {
        return err;
    }

    // set status light to RGB mode
    msg.port = REMOTE_PORT_STATUS_LIGHT;
    msg.mode = STATUS_LIGHT_MODE_RGB_0;
    msg.enable_notifications = 0;

    err = pbio_bluetooth_peripheral_write_characteristic(self->peripheral, self->lwp3_char_handle, (const uint8_t *)&msg, sizeof(msg));
    if (err != PBIO_SUCCESS) {
        return err;
    }
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    if (err != PBIO_SUCCESS) {
        return err;
    }

    // set status light to blue.
    err = pb_type_remote_write_light_msg(parent_obj, PBIO_COLOR_BLUE);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    if (err != PBIO_SUCCESS) {
        return err;
    }
    PBIO_OS_ASYNC_END(PBIO_SUCCESS);
}

static mp_obj_t pb_type_remote_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args) {
    PB_PARSE_ARGS_CLASS(n_args, n_kw, args,
        PB_ARG_DEFAULT_NONE(name),
        PB_ARG_DEFAULT_INT(timeout, 10000),
        PB_ARG_DEFAULT_TRUE(connect)
        );

    pb_module_tools_assert_blocking();

    pb_type_lwp3device_obj_t *self = mp_obj_malloc_with_finaliser(pb_type_lwp3device_obj_t, type);
    self->iter = NULL;
    self->noti_num = 0;

    self->hub_kind = LWP3_HUB_KIND_HANDSET;

    self->post_connect_setup_func = pb_type_remote_post_connect;

    self->scan_config = (pbio_bluetooth_peripheral_connect_config_t) {
        .match_adv = pb_type_lwp3device_advertisement_matches,
        .match_adv_rsp = pb_type_lwp3device_advertisement_response_matches,
        .notification_handler = pb_type_remote_handle_notification,
        .options = PBIO_BLUETOOTH_PERIPHERAL_OPTIONS_NONE,
    };
    pb_type_lwp3device_set_name_filter_and_timeout(self, name_in, timeout_in);

    self->buttons = pb_type_Keypad_obj_new(MP_OBJ_FROM_PTR(self), pb_type_remote_button_pressed);
    self->light = pb_type_ColorLight_external_obj_new(MP_OBJ_FROM_PTR(self), pb_type_remote_light_on);

    pb_type_lwp3device_intialize_connection(MP_OBJ_FROM_PTR(self), connect_in);
    return MP_OBJ_FROM_PTR(self);
}

static const pb_attr_dict_entry_t pb_type_remote_attr_dict[] = {
    PB_DEFINE_CONST_ATTR_RO(MP_QSTR_buttons, pb_type_lwp3device_obj_t, buttons),
    PB_DEFINE_CONST_ATTR_RO(MP_QSTR_light, pb_type_lwp3device_obj_t, light),
    PB_ATTR_DICT_SENTINEL
};

static const mp_rom_map_elem_t pb_type_remote_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR___del__), MP_ROM_PTR(&pb_type_lwp3device_close_obj) },
    { MP_ROM_QSTR(MP_QSTR_connect), MP_ROM_PTR(&pb_type_lwp3device_connect_obj) },
    { MP_ROM_QSTR(MP_QSTR_disconnect), MP_ROM_PTR(&pb_type_lwp3device_disconnect_obj) },
    { MP_ROM_QSTR(MP_QSTR_name), MP_ROM_PTR(&pb_type_lwp3device_name_obj) },
};
static MP_DEFINE_CONST_DICT(pb_type_remote_locals_dict, pb_type_remote_locals_dict_table);

MP_DEFINE_CONST_OBJ_TYPE(pb_type_remote,
    MP_QSTR_Remote,
    MP_TYPE_FLAG_NONE,
    make_new, pb_type_remote_make_new,
    attr, pb_attribute_handler,
    protocol, pb_type_remote_attr_dict,
    locals_dict, &pb_type_remote_locals_dict);

#endif // PYBRICKS_PY_PUPDEVICES_REMOTE

#if PYBRICKS_PY_PUPDEVICES_TECHNIC_MOVE_HUB

// -----------------------------------------------------------------------------
// pybricks.pupdevices.TechnicMoveHub (special case of LWP3).
// -----------------------------------------------------------------------------

static const uint8_t pb_type_technic_move_hub_setup1[] = {
    0x0d, 0x00, 0x81, 0x36, 0x11, 0x51, 0x00, 0x03, 0x00, 0x00, 0x00, 0x10, 0x00,
};

static const uint8_t pb_type_technic_move_hub_setup2[] = {
    0x0d, 0x00, 0x81, 0x36, 0x11, 0x51, 0x00, 0x03, 0x00, 0x00, 0x00, 0x08, 0x00,
};

static void pb_type_technic_move_hub_handle_notification(void *user, const uint8_t *value, uint32_t size) {
    // Not processing any notifications. We could monitor the hub's internal sensors.
}

static pbio_error_t pb_type_technic_move_hub_post_connect(pbio_os_state_t *state, mp_obj_t parent_obj) {

    pbio_os_state_t unused;

    pbio_error_t err;

    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(parent_obj);

    PBIO_OS_ASYNC_BEGIN(state);

    // Send first setup command.
    err = pbio_bluetooth_peripheral_write_characteristic(self->peripheral,
        self->lwp3_char_handle, pb_type_technic_move_hub_setup1, sizeof(pb_type_technic_move_hub_setup1));
    if (err != PBIO_SUCCESS) {
        return err;
    }
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    if (err != PBIO_SUCCESS) {
        return err;
    }

    // Send second setup command.
    err = pbio_bluetooth_peripheral_write_characteristic(self->peripheral,
        self->lwp3_char_handle, pb_type_technic_move_hub_setup2, sizeof(pb_type_technic_move_hub_setup2));
    if (err != PBIO_SUCCESS) {
        return err;
    }
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    if (err != PBIO_SUCCESS) {
        return err;
    }

    PBIO_OS_ASYNC_END(PBIO_SUCCESS);
}

static mp_obj_t pb_type_technic_move_hub_drive(size_t n_args, const mp_obj_t *pos_args, mp_map_t *kw_args) {
    PB_PARSE_ARGS_METHOD(n_args, pos_args, kw_args,
        pb_type_lwp3device_obj_t, self,
        PB_ARG_REQUIRED(speed),
        PB_ARG_REQUIRED(steering)
        );

    // Steering is a percentage of the calibrated angle. Go just under maximum
    // to avoid pushing against the mechanical constraint.
    uint8_t steering_byte = pbio_int_math_clamp(pb_obj_get_int(steering_in), 97);
    uint8_t speed_byte = pbio_int_math_clamp(pb_obj_get_int(speed_in), 100);

    // Don't repeat again if already sent idential values this many
    // times in this interval.
    const uint8_t max_repeat = 2;
    const uint32_t max_repeat_timeout = 500;

    // Reusing the remote button buffer to store drive state.
    bool identical = speed_byte == self->data[0] && steering_byte == self->data[1];

    // Count identical messages sent in short time span, using center for counter.
    if (!identical || pbio_os_timer_is_expired(&self->timer)) {
        self->data[2] = 0;
    }

    // If we sent the same thing several times within timeout, it probably arrived.
    if (self->data[2] == max_repeat) {
        return wait_or_await_operation(MP_OBJ_FROM_PTR(self));
    }

    // Send command and keep track of the time.
    self->data[0] = speed_byte;
    self->data[1] = steering_byte;
    self->data[2] = pbio_int_math_min(self->data[2] + 1, max_repeat);
    pbio_os_timer_set(&self->timer, max_repeat_timeout);
    uint8_t light_mode = 0;

    const uint8_t cmd[] = {
        0x0d, 0x00, 0x81, 0x36, 0x11, 0x51, 0x00, 0x03, 0x00, speed_byte, steering_byte, light_mode, 0,
    };
    pb_assert(pbio_bluetooth_peripheral_write_characteristic(self->peripheral, self->lwp3_char_handle, cmd, sizeof(cmd)));
    return wait_or_await_operation(MP_OBJ_FROM_PTR(self));
}
static MP_DEFINE_CONST_FUN_OBJ_KW(pb_type_technic_move_hub_drive_obj, 1, pb_type_technic_move_hub_drive);

static mp_obj_t pb_type_technic_move_hub_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args) {
    PB_PARSE_ARGS_CLASS(n_args, n_kw, args,
        PB_ARG_DEFAULT_NONE(name),
        PB_ARG_DEFAULT_INT(timeout, 10000),
        PB_ARG_DEFAULT_TRUE(connect)
        );

    pb_module_tools_assert_blocking();
    pb_type_lwp3device_obj_t *self = mp_obj_malloc_with_finaliser(pb_type_lwp3device_obj_t, type);
    self->iter = NULL;
    self->noti_num = 0;
    self->hub_kind = LWP3_HUB_KIND_TECHNIC_MOVE;
    self->post_connect_setup_func = pb_type_technic_move_hub_post_connect;
    self->scan_config = (pbio_bluetooth_peripheral_connect_config_t) {
        .match_adv = pb_type_lwp3device_advertisement_matches,
        .match_adv_rsp = pb_type_lwp3device_advertisement_response_matches,
        .notification_handler = pb_type_technic_move_hub_handle_notification,
        .options = PBIO_BLUETOOTH_PERIPHERAL_OPTIONS_PAIR,
    };
    pb_type_lwp3device_set_name_filter_and_timeout(self, name_in, timeout_in);
    pb_type_lwp3device_intialize_connection(MP_OBJ_FROM_PTR(self), connect_in);
    return MP_OBJ_FROM_PTR(self);
}

static const mp_rom_map_elem_t pb_type_technic_move_hub_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR___del__), MP_ROM_PTR(&pb_type_lwp3device_close_obj) },
    { MP_ROM_QSTR(MP_QSTR_connect), MP_ROM_PTR(&pb_type_lwp3device_connect_obj) },
    { MP_ROM_QSTR(MP_QSTR_disconnect), MP_ROM_PTR(&pb_type_lwp3device_disconnect_obj) },
    { MP_ROM_QSTR(MP_QSTR_drive), MP_ROM_PTR(&pb_type_technic_move_hub_drive_obj) },
};
static MP_DEFINE_CONST_DICT(pb_type_technic_move_hub_locals_dict, pb_type_technic_move_hub_locals_dict_table);

MP_DEFINE_CONST_OBJ_TYPE(pb_type_technic_move_hub,
    MP_QSTR_TechnicMoveHub,
    MP_TYPE_FLAG_NONE,
    make_new, pb_type_technic_move_hub_make_new,
    locals_dict, &pb_type_technic_move_hub_locals_dict);

#endif // PYBRICKS_PY_PUPDEVICES_TECHNIC_MOVE_HUB

#if PYBRICKS_PY_PUPDEVICES_MARIO

// -----------------------------------------------------------------------------
// pybricks.pupdevices.MarioHub (special case of LWP3).
// -----------------------------------------------------------------------------

#define MARIO_PORT_COLOR (0x01)
#define MARIO_PORT_COLOR_MODE_RGB (0x01)

static const uint8_t pb_type_mario_hub_setup1[] = {
    0x0a, 0x00, 0x41, MARIO_PORT_COLOR, MARIO_PORT_COLOR_MODE_RGB, 0x01, 0x00, 0x00, 0x00, 0x01,
};

static bool pb_type_mario_hub_advertisement_matches(void *user, const uint8_t *data, uint8_t length) {
    pb_type_lwp3device_obj_t *self = user;
    if (!self) {
        return false;
    }

    // Same test as LWP3 advertisement, but allow 3 hub types
    return
        data[3] == 17 /* length */
        && (data[4] == PBIO_BLUETOOTH_AD_DATA_TYPE_128_BIT_SERV_UUID_COMPLETE_LIST
            || data[4] == PBIO_BLUETOOTH_AD_DATA_TYPE_128_BIT_SERV_UUID_INCOMPLETE_LIST)
        && pbio_uuid128_reverse_compare(&data[5], lwp3_hub_service_uuid)
        && (data[26] == LWP3_HUB_KIND_MARIO || data[26] == LWP3_HUB_KIND_LUIGI || data[26] == LWP3_HUB_KIND_PEACH);
}

static void pb_type_mario_hub_handle_notification(void *user, const uint8_t *value, uint32_t size) {

    pb_type_lwp3device_obj_t *self = user;

    // Want only port value messages.
    if (!user || size < 4 || value[2] != 0x45) {
        return;
    }

    // Get RGB values, one byte each.
    if (size == 7 && value[3] == MARIO_PORT_COLOR) {
        memcpy(&self->data[0], &value[4], 3);
    }
}

static pbio_error_t pb_type_mario_hub_post_connect(pbio_os_state_t *state, mp_obj_t parent_obj) {

    pbio_os_state_t unused;
    pbio_error_t err;
    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(parent_obj);

    PBIO_OS_ASYNC_BEGIN(state);

    // Subscribe to RGB color info.
    err = pbio_bluetooth_peripheral_write_characteristic(self->peripheral,
        self->lwp3_char_handle, pb_type_mario_hub_setup1, sizeof(pb_type_mario_hub_setup1));
    if (err != PBIO_SUCCESS) {
        return err;
    }
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    if (err != PBIO_SUCCESS) {
        return err;
    }
    PBIO_OS_ASYNC_END(PBIO_SUCCESS);
}

static pbio_color_t pb_type_mario_hub_color_get_hsv_data(pb_type_lwp3device_obj_t *self) {
    pbio_color_rgb_t rgb = {
        .r = self->data[0],
        .g = self->data[1],
        .b = self->data[2],
    };
    return pbio_color_from_rgb_with_hue_shift(&rgb);
}

static mp_obj_t pb_type_mario_hub_color(mp_obj_t self_in) {
    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);
    if (!pbdrv_bluetooth_peripheral_is_connected(self->peripheral)) {
        pb_assert(PBIO_ERROR_NO_DEV);
    }
    pbio_color_t matched = pbio_color_map_find(&self->color_map, pb_type_mario_hub_color_get_hsv_data(self));
    return pb_color_map_get_color(&self->color_map, matched);
}
static MP_DEFINE_CONST_FUN_OBJ_1(pb_type_mario_hub_color_obj, pb_type_mario_hub_color);

static mp_obj_t pb_type_mario_hub_hsv(mp_obj_t self_in) {
    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);
    if (!pbdrv_bluetooth_peripheral_is_connected(self->peripheral)) {
        pb_assert(PBIO_ERROR_NO_DEV);
    }
    return pb_type_Color_new(pb_type_mario_hub_color_get_hsv_data(self));
}
static MP_DEFINE_CONST_FUN_OBJ_1(pb_type_mario_hub_hsv_obj, pb_type_mario_hub_hsv);

static mp_obj_t pb_type_mario_hub_detectable_colors(size_t n_args, const mp_obj_t *pos_args, mp_map_t *kw_args) {
    PB_PARSE_ARGS_METHOD(n_args, pos_args, kw_args,
        pb_type_lwp3device_obj_t, self,
        PB_ARG_DEFAULT_NONE(colors));
    return pb_color_map_detectable_colors_method(&self->color_map, colors_in);
}
static MP_DEFINE_CONST_FUN_OBJ_KW(pb_type_mario_hub_detectable_colors_obj, 1, pb_type_mario_hub_detectable_colors);

static mp_obj_t pb_type_mario_hub_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args) {
    PB_PARSE_ARGS_CLASS(n_args, n_kw, args,
        PB_ARG_DEFAULT_NONE(name),
        PB_ARG_DEFAULT_INT(timeout, 10000),
        PB_ARG_DEFAULT_TRUE(connect)
        );

    pb_module_tools_assert_blocking();
    pb_type_lwp3device_obj_t *self = mp_obj_malloc_with_finaliser(pb_type_lwp3device_obj_t, type);
    self->iter = NULL;
    self->noti_num = 0;
    self->hub_kind = 0; // Not used, checks for 3 mario types instead.
    self->post_connect_setup_func = pb_type_mario_hub_post_connect;
    self->scan_config = (pbio_bluetooth_peripheral_connect_config_t) {
        .match_adv = pb_type_mario_hub_advertisement_matches,
        .match_adv_rsp = pb_type_lwp3device_advertisement_response_matches,
        .notification_handler = pb_type_mario_hub_handle_notification,
        // Newer Mario firmware versions require pairing. Older firmware
        // versions seem to accept it even if it wasn't required, so always
        // attempt it just in case.
        .options = PBIO_BLUETOOTH_PERIPHERAL_OPTIONS_PAIR,
    };
    pb_type_lwp3device_set_name_filter_and_timeout(self, name_in, timeout_in);
    pb_type_lwp3device_intialize_connection(MP_OBJ_FROM_PTR(self), connect_in);

    pbio_color_map_set_default(&self->color_map);

    return MP_OBJ_FROM_PTR(self);
}

static const mp_rom_map_elem_t pb_type_mario_hub_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR___del__), MP_ROM_PTR(&pb_type_lwp3device_close_obj) },
    { MP_ROM_QSTR(MP_QSTR_connect), MP_ROM_PTR(&pb_type_lwp3device_connect_obj) },
    { MP_ROM_QSTR(MP_QSTR_disconnect), MP_ROM_PTR(&pb_type_lwp3device_disconnect_obj) },
    { MP_ROM_QSTR(MP_QSTR_color), MP_ROM_PTR(&pb_type_mario_hub_color_obj) },
    { MP_ROM_QSTR(MP_QSTR_hsv), MP_ROM_PTR(&pb_type_mario_hub_hsv_obj) },
    { MP_ROM_QSTR(MP_QSTR_detectable_colors), MP_ROM_PTR(&pb_type_mario_hub_detectable_colors_obj) },
};
static MP_DEFINE_CONST_DICT(pb_type_mario_hub_locals_dict, pb_type_mario_hub_locals_dict_table);

MP_DEFINE_CONST_OBJ_TYPE(pb_type_mario_hub,
    MP_QSTR_MarioHub,
    MP_TYPE_FLAG_NONE,
    make_new, pb_type_mario_hub_make_new,
    locals_dict, &pb_type_mario_hub_locals_dict);

#endif // PYBRICKS_PY_PUPDEVICES_MARIO

#if PYBRICKS_PY_PUPDEVICES_DUPLO_TRAIN

// -----------------------------------------------------------------------------
// pybricks.pupdevices.DuploTrain (special case of LWP3).
// -----------------------------------------------------------------------------

#define DUPLO_OLD_PORT_COLOR (0x12)
#define DUPLO_OLD_PORT_COLOR_MODE_RGB (0x03)
#define DUPLO_OLD_PORT_SPEED (0x13)
#define DUPLO_OLD_PORT_SPEED_MODE_SPEED (0x00)

#define DUPLO_NEW_PORT_COLOR (0x33)
#define DUPLO_NEW_PORT_COLOR_MODE_TAG (0x00)
#define DUPLO_NEW_PORT_SPEED (0x36)
#define DUPLO_NEW_PORT_SPEED_MODE_SPEED (2)

static const uint8_t pb_type_duplo_train_old_activate_speaker[] = {
    0x0a, 0x00, 0x41, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x01,
};

static pbio_error_t pb_type_duplo_train_subscribe_values(pb_type_lwp3device_obj_t *self, uint8_t port, uint8_t mode) {
    const uint8_t subscribe[] = {
        0x0a, 0x00, 0x41, port, mode, 0x01, 0x00, 0x00, 0x00, 0x01,
    };
    return pbio_bluetooth_peripheral_write_characteristic(self->peripheral, self->lwp3_char_handle, subscribe, sizeof(subscribe));
}

static void pb_type_duplo_train_handle_notification(void *user, const uint8_t *value, uint32_t size) {

    pb_type_lwp3device_obj_t *self = user;

    // Want only port value messages.
    if (!user || size < 4 || value[2] != 0x45) {
        return;
    }

    uint8_t port = value[3];

    // Get speed as two-byte value for either train.
    if (size == 6 && (port == DUPLO_NEW_PORT_SPEED || port == DUPLO_OLD_PORT_SPEED)) {
        memcpy(&self->data[0], &value[4], 2);
    }

    // Store tag id bytes for new trains.
    if (size == 6 && port == DUPLO_NEW_PORT_COLOR) {
        memcpy(&self->data[2], &value[4], 2);
    }

    // Store rgb bytes for old trains.
    if (size == 10 && port == DUPLO_OLD_PORT_COLOR) {
        memcpy(&self->data[2], &value[4], 6);
    }
}

static pbio_error_t pb_type_duplo_train_post_connect(pbio_os_state_t *state, mp_obj_t parent_obj) {

    pbio_os_state_t unused;

    pbio_error_t err;

    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(parent_obj);

    PBIO_OS_ASYNC_BEGIN(state);

    // Activate speaker.
    err = pbio_bluetooth_peripheral_write_characteristic(self->peripheral,
        self->lwp3_char_handle, pb_type_duplo_train_old_activate_speaker, sizeof(pb_type_duplo_train_old_activate_speaker));
    if (err != PBIO_SUCCESS) {
        return err;
    }
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    if (err != PBIO_SUCCESS) {
        return err;
    }

    // Subscribe to color sensor.
    if (self->hub_kind == LWP3_HUB_KIND_DUPLO_TRAIN_BLACK) {
        err = pb_type_duplo_train_subscribe_values(self, DUPLO_OLD_PORT_COLOR, DUPLO_OLD_PORT_COLOR_MODE_RGB);
    } else {
        err = pb_type_duplo_train_subscribe_values(self, DUPLO_NEW_PORT_COLOR, DUPLO_NEW_PORT_COLOR_MODE_TAG);
    }
    if (err != PBIO_SUCCESS) {
        return err;
    }
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    if (err != PBIO_SUCCESS) {
        return err;
    }

    // Subscribe to speed.
    if (self->hub_kind == LWP3_HUB_KIND_DUPLO_TRAIN_BLACK) {
        err = pb_type_duplo_train_subscribe_values(self, DUPLO_OLD_PORT_SPEED, DUPLO_OLD_PORT_SPEED_MODE_SPEED);
    } else {
        err = pb_type_duplo_train_subscribe_values(self, DUPLO_NEW_PORT_SPEED, DUPLO_NEW_PORT_SPEED_MODE_SPEED);
    }
    if (err != PBIO_SUCCESS) {
        return err;
    }
    PBIO_OS_AWAIT(state, &unused, err = pbio_bluetooth_await_peripheral_command(&unused, self->peripheral));
    if (err != PBIO_SUCCESS) {
        return err;
    }

    PBIO_OS_ASYNC_END(PBIO_SUCCESS);
}

static mp_obj_t pb_type_duplo_train_drive(size_t n_args, const mp_obj_t *pos_args, mp_map_t *kw_args) {
    PB_PARSE_ARGS_METHOD(n_args, pos_args, kw_args,
        pb_type_lwp3device_obj_t, self,
        PB_ARG_REQUIRED(power));

    uint8_t power_byte = pbio_int_math_clamp(pb_obj_get_int(power_in), 100);
    uint8_t port_byte = self->hub_kind == LWP3_HUB_KIND_DUPLO_TRAIN_BLACK ? 0x00 : 0x32;
    uint8_t mode_byte = 0x00;
    const uint8_t message[] = {
        0x08, 0x00, 0x81, port_byte, 0x01, 0x51, mode_byte, power_byte
    };
    pb_assert(pbio_bluetooth_peripheral_write_characteristic(self->peripheral, self->lwp3_char_handle, message, sizeof(message)));
    return wait_or_await_operation(MP_OBJ_FROM_PTR(self));
}
static MP_DEFINE_CONST_FUN_OBJ_KW(pb_type_duplo_train_drive_obj, 1, pb_type_duplo_train_drive);

static mp_obj_t pb_type_duplo_train_headlights(size_t n_args, const mp_obj_t *pos_args, mp_map_t *kw_args) {
    PB_PARSE_ARGS_METHOD(n_args, pos_args, kw_args,
        pb_type_lwp3device_obj_t, self,
        PB_ARG_REQUIRED(color));

    pbio_color_t hsv = pb_type_Color_get_hsv(color_in);
    uint16_t h = pbio_color_get_h(hsv);
    uint8_t s = pbio_color_get_s(hsv);
    int8_t v = pbio_color_get_v(hsv);

    if (self->hub_kind == LWP3_HUB_KIND_DUPLO_TRAIN_BLACK) {
        uint8_t id;
        if (s < 10) {
            // Desaturated, so pick white or black.
            id = v > 50 ? 10 : 0;
        } else if (h < 15) {
            id = 9; // red
        } else if (h < 45) {
            id = 8; // orange
        } else if (h < 90) {
            id = 7; // yellow
        } else if (h < 150) {
            id = 6; // green
        } else if (h < 170) {
            id = 5; // torquoise
        } else if (h < 210) {
            id = 4; // light blue
        } else if (h < 270) {
            id = 3; // blue
        } else if (h < 305) {
            id = 2; // magenta
        } else {
            id = 1; // violet red
        }
        const uint8_t message_old[] = {
            0x08, 0x00, 0x81, 0x11, 0x11, 0x51, 0x00, id
        };
        pb_assert(pbio_bluetooth_peripheral_write_characteristic(self->peripheral, self->lwp3_char_handle, message_old, sizeof(message_old)));
    } else {
        uint8_t id;
        if (s < 10) {
            // Desaturated, so pick white or black.
            id = v > 50 ? 1 : 0;
        } else if (h < 15) {
            id = 2; // red
        } else if (h < 90) {
            id = 4; // yellow/orange
        } else if (h < 150) {
            id = 5; // green
        } else if (h < 210) {
            id = 3; // light blue
        } else if (h < 270) {
            id = 15; // blue
        } else {
            id = 14; // violet red
        }
        const uint8_t message_new[] = {
            10, 0, 129, 52, 17, 0x51, 0x01, 0x04, 0x01, id
        };
        pb_assert(pbio_bluetooth_peripheral_write_characteristic(self->peripheral, self->lwp3_char_handle, message_new, sizeof(message_new)));
    }
    return wait_or_await_operation(MP_OBJ_FROM_PTR(self));
}
static MP_DEFINE_CONST_FUN_OBJ_KW(pb_type_duplo_train_headlights_obj, 1, pb_type_duplo_train_headlights);

static mp_obj_t pb_type_duplo_train_sound(size_t n_args, const mp_obj_t *pos_args, mp_map_t *kw_args) {
    PB_PARSE_ARGS_METHOD(n_args, pos_args, kw_args,
        pb_type_lwp3device_obj_t, self,
        PB_ARG_REQUIRED(sound));

    qstr selection = mp_obj_str_get_qstr(sound_in);
    uint8_t sound_byte;

    switch (selection) {
        case MP_QSTR_brake:
            sound_byte = 3;
            break;
        case MP_QSTR_depart:
            sound_byte = 5;
            break;
        case MP_QSTR_water:
            sound_byte = 7;
            break;
        case MP_QSTR_horn:
            sound_byte = 9;
            break;
        case MP_QSTR_steam:
            sound_byte = 10;
            break;
        default:
            sound_byte = 0;
            break;
    }

    if (self->hub_kind == LWP3_HUB_KIND_DUPLO_TRAIN_BLACK) {
        const uint8_t message_old[] = {
            0x08, 0x00, 0x81, 0x01, 0x11, 0x51, 0x01, sound_byte
        };
        if (sound_byte) {
            pb_assert(pbio_bluetooth_peripheral_write_characteristic(self->peripheral, self->lwp3_char_handle, message_old, sizeof(message_old)));
        }
    } else {
        // Revisit: Figure out other sounds for second generation Duplo Hub.
        const uint8_t message_new[] = {
            9, 0, 129, 52, 17, 0x51, 1, 7, 1
        };
        pb_assert(pbio_bluetooth_peripheral_write_characteristic(self->peripheral, self->lwp3_char_handle, message_new, sizeof(message_new)));
    }

    return wait_or_await_operation(MP_OBJ_FROM_PTR(self));
}
static MP_DEFINE_CONST_FUN_OBJ_KW(pb_type_duplo_train_sound_obj, 1, pb_type_duplo_train_sound);

static mp_obj_t pb_type_duplo_train_speed(mp_obj_t self_in) {
    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);
    if (!pbdrv_bluetooth_peripheral_is_connected(self->peripheral)) {
        pb_assert(PBIO_ERROR_NO_DEV);
    }
    return mp_obj_new_int((int16_t)pbio_get_uint16_le(&self->data[0]));
}
static MP_DEFINE_CONST_FUN_OBJ_1(pb_type_duplo_train_speed_obj,  pb_type_duplo_train_speed);

static uint8_t rgb_to_byte(uint8_t *data) {
    const int32_t max = 1900;
    return pbio_int_math_clamp(pbio_get_uint16_le(data), max) * 255 / max;
}


static mp_obj_t pb_type_duplo_train_color(mp_obj_t self_in) {
    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);
    if (!pbdrv_bluetooth_peripheral_is_connected(self->peripheral)) {
        pb_assert(PBIO_ERROR_NO_DEV);
    }
    if (self->hub_kind == LWP3_HUB_KIND_DUPLO_TRAIN_BLACK) {
        // The basic color ID mode does not register the newer color tags,
        // so we use RGB mode and convert to HSV to detect them anyway. Since
        // this is pretty niche, we won't introduce new color objects just for
        // these tags, but just round them to the nearest available color.
        const pbio_color_rgb_t rgb = {
            .r = rgb_to_byte(&self->data[2]),
            .g = rgb_to_byte(&self->data[4]),
            .b = rgb_to_byte(&self->data[6]),
        };
        pbio_color_t hsv = pbio_color_from_rgb(&rgb);
        uint16_t h = pbio_color_get_h(hsv);
        uint8_t s = pbio_color_get_s(hsv);
        int8_t v = pbio_color_get_v(hsv);
        if (v > 30 && h > 235 && h < 270 && s < 50) {
            // purple star tag
            return MP_OBJ_FROM_PTR(&pb_Color_VIOLET_obj);
        }
        if (v > 60 && h > 190 && h < 230 && s < 40) {
            // pink home tag
            return MP_OBJ_FROM_PTR(&pb_Color_MAGENTA_obj);
        }
        if (h > 70 && h < 110 && s > 50) {
            // green leaf tag
            return MP_OBJ_FROM_PTR(&pb_Color_CYAN_obj);
        }
        // Deal with unsaturated colors.
        if (s < 50) {
            return v > 75 ?
                   MP_OBJ_FROM_PTR(&pb_Color_WHITE_obj):
                   MP_OBJ_FROM_PTR(&pb_Color_NONE_obj);
        }
        // What remains are pure saturated colors, so go by hue.
        if (h > 300 || h < 20) {
            return MP_OBJ_FROM_PTR(&pb_Color_RED_obj);
        }
        if (h < 85) {
            return MP_OBJ_FROM_PTR(&pb_Color_YELLOW_obj);
        }
        if (h < 180) {
            return MP_OBJ_FROM_PTR(&pb_Color_GREEN_obj);
        }
        return MP_OBJ_FROM_PTR(&pb_Color_BLUE_obj);
    } else {
        // The second generation hub does not appear to have any color modes.
        // We only get tag events, so the color is restricted to the last seen
        // tag. We can't know if we are currently still on that tag or not.
        // There might be some logic to these tag IDs, but we've just tried
        // all of them, resulting in these two byte IDs.
        switch (pbio_get_uint16_le(&self->data[2])) {
            case 1:
                return MP_OBJ_FROM_PTR(&pb_Color_WHITE_obj);
            case 24:
                return MP_OBJ_FROM_PTR(&pb_Color_YELLOW_obj);
            case 119:
                // green leaf tag
                return MP_OBJ_FROM_PTR(&pb_Color_CYAN_obj);
            case 321:
                return MP_OBJ_FROM_PTR(&pb_Color_BLUE_obj);
            case 324:
                // purple star tag
                return MP_OBJ_FROM_PTR(&pb_Color_VIOLET_obj);
            case 353:
                // pink home tag
                return MP_OBJ_FROM_PTR(&pb_Color_MAGENTA_obj);
            case 28:
                return MP_OBJ_FROM_PTR(&pb_Color_GREEN_obj);
            case 21:
                return MP_OBJ_FROM_PTR(&pb_Color_RED_obj);
            default:
                return MP_OBJ_FROM_PTR(&pb_Color_NONE_obj);
        }
    }
}
static MP_DEFINE_CONST_FUN_OBJ_1(pb_type_duplo_train_color_obj,  pb_type_duplo_train_color);

static bool pb_type_lwp3device_duplo_train_advertisement_matches(void *user, const uint8_t *data, uint8_t length) {

    pb_type_lwp3device_obj_t *self = user;
    if (!self) {
        return false;
    }

    // Match both duplo train IDs.
    bool match = data[3] == 17 /* length */
        && (data[4] == PBIO_BLUETOOTH_AD_DATA_TYPE_128_BIT_SERV_UUID_COMPLETE_LIST
            || data[4] == PBIO_BLUETOOTH_AD_DATA_TYPE_128_BIT_SERV_UUID_INCOMPLETE_LIST)
        && pbio_uuid128_reverse_compare(&data[5], lwp3_hub_service_uuid)
        && (data[26] == LWP3_HUB_KIND_DUPLO_TRAIN_BLACK || data[26] == LWP3_HUB_KIND_DUPLO_TRAIN_BLUE);

    if (match) {
        self->hub_kind = data[26];

        // New hub needs pairing. Old one does not. Dynamically set it here
        // during discovery, so we can apply it when we connect later.
        if (self->peripheral) {
            self->peripheral->config.options = self->hub_kind == LWP3_HUB_KIND_DUPLO_TRAIN_BLUE ?
                PBIO_BLUETOOTH_PERIPHERAL_OPTIONS_PAIR :
                PBIO_BLUETOOTH_PERIPHERAL_OPTIONS_NONE;
        }
    }

    return match;
}

static mp_obj_t pb_type_duplo_train_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args) {
    PB_PARSE_ARGS_CLASS(n_args, n_kw, args,
        PB_ARG_DEFAULT_NONE(name),
        PB_ARG_DEFAULT_INT(timeout, 10000),
        PB_ARG_DEFAULT_TRUE(connect)
        );

    pb_module_tools_assert_blocking();
    pb_type_lwp3device_obj_t *self = mp_obj_malloc_with_finaliser(pb_type_lwp3device_obj_t, type);
    self->iter = NULL;
    self->noti_num = 0;
    self->hub_kind = 0; // Populated during advertising to allow two types.
    self->post_connect_setup_func = pb_type_duplo_train_post_connect;
    self->scan_config = (pbio_bluetooth_peripheral_connect_config_t) {
        .match_adv = pb_type_lwp3device_duplo_train_advertisement_matches,
        .match_adv_rsp = pb_type_lwp3device_advertisement_response_matches,
        .notification_handler = pb_type_duplo_train_handle_notification,
        .options = PBIO_BLUETOOTH_PERIPHERAL_OPTIONS_NONE,
    };
    pb_type_lwp3device_set_name_filter_and_timeout(self, name_in, timeout_in);
    pb_type_lwp3device_intialize_connection(MP_OBJ_FROM_PTR(self), connect_in);
    return MP_OBJ_FROM_PTR(self);
}

static const mp_rom_map_elem_t pb_type_duplo_train_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR___del__), MP_ROM_PTR(&pb_type_lwp3device_close_obj) },
    { MP_ROM_QSTR(MP_QSTR_connect), MP_ROM_PTR(&pb_type_lwp3device_connect_obj) },
    { MP_ROM_QSTR(MP_QSTR_disconnect), MP_ROM_PTR(&pb_type_lwp3device_disconnect_obj) },
    { MP_ROM_QSTR(MP_QSTR_drive), MP_ROM_PTR(&pb_type_duplo_train_drive_obj) },
    { MP_ROM_QSTR(MP_QSTR_headlights), MP_ROM_PTR(&pb_type_duplo_train_headlights_obj) },
    { MP_ROM_QSTR(MP_QSTR_speed), MP_ROM_PTR(&pb_type_duplo_train_speed_obj) },
    { MP_ROM_QSTR(MP_QSTR_color), MP_ROM_PTR(&pb_type_duplo_train_color_obj) },
    { MP_ROM_QSTR(MP_QSTR_sound), MP_ROM_PTR(&pb_type_duplo_train_sound_obj) },
};
static MP_DEFINE_CONST_DICT(pb_type_duplo_train_locals_dict, pb_type_duplo_train_locals_dict_table);

MP_DEFINE_CONST_OBJ_TYPE(pb_type_duplo_train,
    MP_QSTR_DuploTrain,
    MP_TYPE_FLAG_NONE,
    make_new, pb_type_duplo_train_make_new,
    locals_dict, &pb_type_duplo_train_locals_dict);

#endif // PYBRICKS_PY_PUPDEVICES_DUPLO_TRAIN

#if PYBRICKS_PY_IODEVICES_LWP3_DEVICE

// -----------------------------------------------------------------------------
// pybricks.iodevices.LWP3Device (most generic LWP3).
// -----------------------------------------------------------------------------

static void pb_type_lwp3device_handle_notification_generic(void *user, const uint8_t *value, uint32_t size) {

    pb_type_lwp3device_obj_t *self = user;
    if (!self || !self->noti_num) {
        // Allocated data not ready.
        return;
    }

    // Buffer is full, so drop oldest sample by advancing read index.
    if (self->noti_data_full) {
        self->noti_idx_read = (self->noti_idx_read + 1) % self->noti_num;
    }

    memcpy(&self->notification_buffer[self->noti_idx_write * LWP3_MAX_MESSAGE_SIZE], &value[0], (size < LWP3_MAX_MESSAGE_SIZE) ? size : LWP3_MAX_MESSAGE_SIZE);
    self->noti_idx_write = (self->noti_idx_write + 1) % self->noti_num;

    // After writing it is full if the _next_ write will override the
    // to-be-read data. If it was already full when we started writing, both
    // indexes have now advanced so it is still full now.
    self->noti_data_full = self->noti_idx_read == self->noti_idx_write;
}

static mp_obj_t pb_type_lwp3device_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args) {
    PB_PARSE_ARGS_CLASS(n_args, n_kw, args,
        PB_ARG_REQUIRED(hub_kind),
        PB_ARG_DEFAULT_NONE(name),
        PB_ARG_DEFAULT_INT(timeout, 10000),
        PB_ARG_DEFAULT_FALSE(pair),
        PB_ARG_DEFAULT_INT(num_notifications, 8),
        PB_ARG_DEFAULT_TRUE(connect)
        );

    size_t noti_num = mp_obj_get_int(num_notifications_in);
    if (!noti_num) {
        noti_num = 1;
    }

    pb_type_lwp3device_obj_t *self = mp_obj_malloc_var_with_finaliser(pb_type_lwp3device_obj_t, notification_buffer, uint8_t, LWP3_MAX_MESSAGE_SIZE * noti_num, type);
    self->iter = NULL;
    self->noti_num = noti_num;

    self->hub_kind = mp_obj_get_int(hub_kind_in);
    self->scan_config = (pbio_bluetooth_peripheral_connect_config_t) {
        .match_adv = pb_type_lwp3device_advertisement_matches,
        .match_adv_rsp = pb_type_lwp3device_advertisement_response_matches,
        .notification_handler = pb_type_lwp3device_handle_notification_generic,
        .options = mp_obj_is_true(pair_in) ? PBIO_BLUETOOTH_PERIPHERAL_OPTIONS_PAIR : PBIO_BLUETOOTH_PERIPHERAL_OPTIONS_NONE,
    };
    self->post_connect_setup_func = NULL;
    pb_type_lwp3device_set_name_filter_and_timeout(self, name_in, timeout_in);

    pb_module_tools_assert_blocking();

    pb_type_lwp3device_intialize_connection(MP_OBJ_FROM_PTR(self), connect_in);
    return MP_OBJ_FROM_PTR(self);
}

static mp_obj_t lwp3device_write(mp_obj_t self_in, mp_obj_t buf_in) {

    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);

    mp_buffer_info_t bufinfo;
    mp_get_buffer_raise(buf_in, &bufinfo, MP_BUFFER_READ);

    if (bufinfo.len < LWP3_HEADER_SIZE || bufinfo.len > LWP3_MAX_MESSAGE_SIZE) {
        mp_raise_ValueError(MP_ERROR_TEXT("bad length"));
    }
    if (((uint8_t *)bufinfo.buf)[0] != bufinfo.len) {
        mp_raise_ValueError(MP_ERROR_TEXT("length in header wrong"));
    }

    pb_assert(pbio_bluetooth_peripheral_write_characteristic(self->peripheral, self->lwp3_char_handle, (const uint8_t *)bufinfo.buf, bufinfo.len));
    return wait_or_await_operation(self_in);
}
static MP_DEFINE_CONST_FUN_OBJ_2(lwp3device_write_obj, lwp3device_write);

static mp_obj_t lwp3device_read(mp_obj_t self_in) {
    pb_type_lwp3device_obj_t *self = MP_OBJ_TO_PTR(self_in);

    if (!pbdrv_bluetooth_peripheral_is_connected(self->peripheral)) {
        pb_assert(PBIO_ERROR_NO_DEV);
    }

    if (!self->noti_num) {
        pb_assert(PBIO_ERROR_FAILED);
    }

    if (!self->noti_data_full && self->noti_idx_write == self->noti_idx_read) {
        return mp_const_none;
    }

    // Update index before returning, else bad values would not be cleared.
    uint8_t index = self->noti_idx_read;
    self->noti_data_full = false;
    self->noti_idx_read = (self->noti_idx_read + 1) % self->noti_num;

    // First byte is the size.
    uint8_t len = self->notification_buffer[index * LWP3_MAX_MESSAGE_SIZE];
    if (len < LWP3_HEADER_SIZE || len > LWP3_MAX_MESSAGE_SIZE) {
        // This is rare but it can happen sometimes. It is better to just
        // ignore it rather than raise and crash the user application.
        return mp_const_none;
    }

    // Allocation of the return object may drive the runloop and process
    // new incoming messages, so copy data atomically before that happens.
    uint8_t message[LWP3_MAX_MESSAGE_SIZE];
    memcpy(message, &self->notification_buffer[index * LWP3_MAX_MESSAGE_SIZE], len);
    return mp_obj_new_bytes(message, len);
}
static MP_DEFINE_CONST_FUN_OBJ_1(lwp3device_read_obj, lwp3device_read);

static const mp_rom_map_elem_t pb_type_lwp3device_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR___del__), MP_ROM_PTR(&pb_type_lwp3device_close_obj) },
    { MP_ROM_QSTR(MP_QSTR_connect), MP_ROM_PTR(&pb_type_lwp3device_connect_obj) },
    { MP_ROM_QSTR(MP_QSTR_disconnect), MP_ROM_PTR(&pb_type_lwp3device_disconnect_obj) },
    { MP_ROM_QSTR(MP_QSTR_name), MP_ROM_PTR(&pb_type_lwp3device_name_obj) },
    { MP_ROM_QSTR(MP_QSTR_write), MP_ROM_PTR(&lwp3device_write_obj) },
    { MP_ROM_QSTR(MP_QSTR_read), MP_ROM_PTR(&lwp3device_read_obj) },
};
static MP_DEFINE_CONST_DICT(pb_type_lwp3device_locals_dict, pb_type_lwp3device_locals_dict_table);

MP_DEFINE_CONST_OBJ_TYPE(pb_type_lwp3device,
    MP_QSTR_LWP3Device,
    MP_TYPE_FLAG_NONE,
    make_new, pb_type_lwp3device_make_new,
    locals_dict, &pb_type_lwp3device_locals_dict);

#endif // PYBRICKS_PY_IODEVICES_LWP3_DEVICE

#endif // PYBRICKS_PY_IODEVICES_LWP3_DEVICE || PYBRICKS_PY_PUPDEVICES
