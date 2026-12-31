// SPDX-License-Identifier: MIT
// Copyright (c) 2018-2023 The Pybricks Authors

#include "py/mpconfig.h"

#if PYBRICKS_PY_HUBS && PYBRICKS_HUB_PRIMEHUB

#if !PYBRICKS_PY_COMMON_LIGHT_MATRIX || !PYBRICKS_PY_PARAMETERS_BUTTON
#error "PYBRICKS_PY_COMMON_LIGHT_MATRIX and PYBRICKS_PY_PARAMETERS_BUTTON must be enabled."
#endif

#include <pbdrv/button.h>

#include <pbio/button.h>
#include <pbio/util.h>

#include <pbsys/light.h>

#include "py/runtime.h"
#include "py/obj.h"

#include <pybricks/util_mp/pb_obj_helper.h>
#include <pybricks/util_mp/pb_kwarg_helper.h>
#include <pybricks/util_pb/pb_error.h>

#include <pybricks/common.h>
#include <pybricks/hubs.h>
#include <pybricks/messaging/messaging.h>
#include <pybricks/tools/pb_type_matrix.h>

typedef struct _hubs_PrimeHub_obj_t {
    mp_obj_base_t base;
    mp_obj_t battery;
    #if PYBRICKS_PY_MESSAGING_BLE_RADIO_OLD
    mp_obj_t ble;
    #endif
    mp_obj_t buttons;
    mp_obj_t charger;
    mp_obj_t display;
    mp_obj_t imu;
    mp_obj_t light;
    mp_obj_t speaker;
    mp_obj_t system;
} hubs_PrimeHub_obj_t;

static mp_obj_t pb_type_primehub_button_pressed(mp_obj_t parent_obj) {
    pbio_button_flags_t flags = pbdrv_button_get_pressed();
    mp_obj_t pressed[4];
    size_t num = 0;
    if (flags & PBIO_BUTTON_LEFT) {
        pressed[num++] = pb_type_button_new(MP_QSTR_LEFT);
    }
    if (flags & PBIO_BUTTON_RIGHT) {
        pressed[num++] = pb_type_button_new(MP_QSTR_RIGHT);
    }
    if (flags & PBIO_BUTTON_CENTER) {
        pressed[num++] = pb_type_button_new(MP_QSTR_CENTER);
    }
    if (flags & PBIO_BUTTON_RIGHT_UP) {
        pressed[num++] = pb_type_button_new(MP_QSTR_BLUETOOTH);
    }
    return mp_obj_new_set(num, pressed);
}

static mp_obj_t hubs_PrimeHub_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args) {
    PB_PARSE_ARGS_CLASS(n_args, n_kw, args,
        PB_ARG_DEFAULT_OBJ(top_side, pb_type_Axis_Z_obj),
        PB_ARG_DEFAULT_OBJ(front_side, pb_type_Axis_X_obj)
        #if PYBRICKS_PY_MESSAGING_BLE_RADIO_OLD
        , PB_ARG_DEFAULT_NONE(broadcast_channel)
        , PB_ARG_DEFAULT_OBJ(observe_channels, mp_const_empty_tuple_obj)
        #endif
        );

    hubs_PrimeHub_obj_t *self = mp_obj_malloc(hubs_PrimeHub_obj_t, type);
    self->battery = MP_OBJ_FROM_PTR(&pb_module_battery);
    #if PYBRICKS_PY_MESSAGING_BLE_RADIO_OLD
    self->ble = pb_type_BLE_new(broadcast_channel_in, observe_channels_in);
    #endif
    self->buttons = pb_type_Keypad_obj_new(MP_OBJ_FROM_PTR(self), pb_type_primehub_button_pressed);
    self->charger = pb_type_Charger_obj_new();
    self->display = pb_type_LightMatrix_obj_new(pbsys_hub_light_matrix);
    self->imu = pb_type_IMU_obj_new(MP_OBJ_FROM_PTR(self), top_side_in, front_side_in);
    self->light = common_ColorLight_internal_obj_new(pbsys_status_light_main);
    self->speaker = mp_call_function_0(MP_OBJ_FROM_PTR(&pb_type_Speaker));
    self->system = MP_OBJ_FROM_PTR(&pb_type_System);
    return MP_OBJ_FROM_PTR(self);
}

static const pb_attr_dict_entry_t hubs_PrimeHub_attr_dict[] = {
    PB_DEFINE_CONST_ATTR_RO(MP_QSTR_battery, hubs_PrimeHub_obj_t, battery),
    #if PYBRICKS_PY_MESSAGING_BLE_RADIO_OLD
    PB_DEFINE_CONST_ATTR_RO(MP_QSTR_ble, hubs_PrimeHub_obj_t, ble),
    #endif
    PB_DEFINE_CONST_ATTR_RO(MP_QSTR_buttons, hubs_PrimeHub_obj_t, buttons),
    PB_DEFINE_CONST_ATTR_RO(MP_QSTR_charger, hubs_PrimeHub_obj_t, charger),
    PB_DEFINE_CONST_ATTR_RO(MP_QSTR_display, hubs_PrimeHub_obj_t, display),
    PB_DEFINE_CONST_ATTR_RO(MP_QSTR_imu, hubs_PrimeHub_obj_t, imu),
    PB_DEFINE_CONST_ATTR_RO(MP_QSTR_light, hubs_PrimeHub_obj_t, light),
    PB_DEFINE_CONST_ATTR_RO(MP_QSTR_speaker, hubs_PrimeHub_obj_t, speaker),
    PB_DEFINE_CONST_ATTR_RO(MP_QSTR_system, hubs_PrimeHub_obj_t, system),
    PB_ATTR_DICT_SENTINEL
};

MP_DEFINE_CONST_OBJ_TYPE(pb_type_ThisHub,
    PYBRICKS_HUB_CLASS_NAME,
    MP_TYPE_FLAG_NONE,
    make_new, hubs_PrimeHub_make_new,
    attr, pb_attribute_handler,
    protocol, hubs_PrimeHub_attr_dict);

#endif // PYBRICKS_PY_HUBS && PYBRICKS_HUB_PRIMEHUB
