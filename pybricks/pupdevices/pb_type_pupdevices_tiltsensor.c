// SPDX-License-Identifier: MIT
// Copyright (c) 2018-2023 The Pybricks Authors

#include "py/mpconfig.h"

#if PYBRICKS_PY_PUPDEVICES

#include <pybricks/common.h>
#include <pybricks/parameters.h>
#include <pybricks/pupdevices.h>
#include <pybricks/common/pb_type_device.h>

#include <pybricks/util_mp/pb_kwarg_helper.h>
#include <pybricks/util_mp/pb_obj_helper.h>

// Class structure for TiltSensor
typedef struct _pupdevices_TiltSensor_obj_t {
    pb_type_device_obj_base_t device_base;
} pupdevices_TiltSensor_obj_t;

// pybricks.pupdevices.TiltSensor.__init__
static mp_obj_t pupdevices_TiltSensor_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args) {
    return pb_type_device_make_new(type, n_args, n_kw, args, sizeof(pupdevices_TiltSensor_obj_t), LEGO_DEVICE_TYPE_ID_WEDO2_TILT_SENSOR);
}

// pybricks.pupdevices.TiltSensor.tilt
static mp_obj_t get_tilt(mp_obj_t self_in) {
    // The first two values of the CAL mode are the same as the ANGLE mode.
    // Using CAL for everything means no mode switching between tilt and up.
    int8_t *tilt = pb_type_device_get_data(self_in, LEGO_DEVICE_MODE_PUP_WEDO2_TILT_SENSOR__CAL);
    mp_obj_t ret[2];
    ret[0] = mp_obj_new_int(tilt[1]);
    ret[1] = mp_obj_new_int(tilt[0]);
    return mp_obj_new_tuple(MP_ARRAY_SIZE(ret), ret);
}
static PB_DEFINE_CONST_TYPE_DEVICE_METHOD_OBJ(get_tilt_obj, LEGO_DEVICE_MODE_PUP_WEDO2_TILT_SENSOR__CAL, get_tilt);

// pybricks.pupdevices.TiltSensor.up
static mp_obj_t get_up(mp_obj_t self_in) {
    // This mode gives roll, pitch when flat, and a third value. Together,
    // they can be used to find out which side is up despite the +/- 45 degree
    // cap on the tilt values.
    int8_t *data = pb_type_device_get_data(self_in, LEGO_DEVICE_MODE_PUP_WEDO2_TILT_SENSOR__CAL);
    int8_t roll = data[0];
    int8_t pitch = data[1];
    int8_t vertical = data[2];

    int abs_roll = roll < 0 ? -roll : roll;
    int abs_pitch = pitch < 0 ? -pitch : pitch;
    int abs_vertical = vertical < 0 ? -vertical : vertical;

    // Mostly flat (upright or upside down).
    if (abs_vertical >= abs_pitch && abs_vertical >= abs_roll) {
        return MP_OBJ_FROM_PTR(vertical >= 0 ? &pb_Side_TOP_obj : &pb_Side_BOTTOM_obj);
    }

    // Standing on the back or front side. Negative pitch means the front is
    // raised, consistent with the hub IMU.
    if (abs_pitch >= abs_roll) {
        return MP_OBJ_FROM_PTR(pitch < 0 ? &pb_Side_FRONT_obj : &pb_Side_BACK_obj);
    }

    // Standing on the right or left side. Positive roll means the left side
    // is raised, consistent with the hub IMU.
    return MP_OBJ_FROM_PTR(roll > 0 ? &pb_Side_LEFT_obj : &pb_Side_RIGHT_obj);
}
static PB_DEFINE_CONST_TYPE_DEVICE_METHOD_OBJ(get_up_obj, LEGO_DEVICE_MODE_PUP_WEDO2_TILT_SENSOR__CAL, get_up);

// dir(pybricks.pupdevices.TiltSensor)
static const mp_rom_map_elem_t pupdevices_TiltSensor_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR_tilt),       MP_ROM_PTR(&get_tilt_obj) },
    { MP_ROM_QSTR(MP_QSTR_up),         MP_ROM_PTR(&get_up_obj) },
};
static MP_DEFINE_CONST_DICT(pupdevices_TiltSensor_locals_dict, pupdevices_TiltSensor_locals_dict_table);

// type(pybricks.pupdevices.TiltSensor)
MP_DEFINE_CONST_OBJ_TYPE(pb_type_pupdevices_TiltSensor,
    MP_QSTR_TiltSensor,
    MP_TYPE_FLAG_NONE,
    make_new, pupdevices_TiltSensor_make_new,
    locals_dict, &pupdevices_TiltSensor_locals_dict);

#endif // PYBRICKS_PY_PUPDEVICES
