// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

// SDCard class for looking at the memory card in the hub. It can only read.

#include "py/mpconfig.h"

#if PYBRICKS_PY_COMMON_SDCARD

#include <string.h>

#include <pbdrv/sdcard.h>
#include <pbio/fat.h>
#include <pbio/sd_volume.h>

#include "py/mperrno.h"
#include "py/obj.h"
#include "py/objstr.h"
#include "py/runtime.h"

#include <pybricks/common.h>
#include <pybricks/util_mp/pb_kwarg_helper.h>
#include <pybricks/util_mp/pb_obj_helper.h>
#include <pybricks/util_pb/pb_error.h>

typedef struct {
    mp_obj_base_t base;
} pb_type_SDCard_obj_t;

static mp_obj_t pb_type_SDCard_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *args) {
    pb_type_SDCard_obj_t *self = mp_obj_malloc(pb_type_SDCard_obj_t, type);
    return MP_OBJ_FROM_PTR(self);
}

// pybricks.common.SDCard.status
//
// Returns (state, kind, failed command, error, controller status). The state
// is 0 without a card, 1 while a card is starting and 2 when it is ready. The
// kind is 1 for a small card (SD) and 2 for a big one (SDHC, SDXC). The rest
// describes the last command that failed, with -1 for none, and is meant for
// finding out why a card does not work.
static mp_obj_t pb_type_SDCard_status(mp_obj_t self_in) {
    pbdrv_sdcard_info_t info;
    pbdrv_sdcard_get_info(&info);

    mp_obj_t items[] = {
        MP_OBJ_NEW_SMALL_INT(info.state),
        MP_OBJ_NEW_SMALL_INT(info.state != PBDRV_SDCARD_STATE_READY ? 0 : info.high_capacity ? 2 : 1),
        MP_OBJ_NEW_SMALL_INT(info.failed_command),
        MP_OBJ_NEW_SMALL_INT(info.failed_error),
        mp_obj_new_int_from_uint(info.failed_status),
    };
    return mp_obj_new_tuple(MP_ARRAY_SIZE(items), items);
}
static MP_DEFINE_CONST_FUN_OBJ_1(pb_type_SDCard_status_obj, pb_type_SDCard_status);

// pybricks.common.SDCard.read_sector
static mp_obj_t pb_type_SDCard_read_sector(mp_obj_t self_in, mp_obj_t sector_in) {
    vstr_t vstr;
    vstr_init_len(&vstr, PBDRV_SDCARD_SECTOR_SIZE);
    pb_assert(pbdrv_sdcard_read_sector(mp_obj_get_int(sector_in), (uint8_t *)vstr.buf));
    return mp_obj_new_bytes_from_vstr(&vstr);
}
static MP_DEFINE_CONST_FUN_OBJ_2(pb_type_SDCard_read_sector_obj, pb_type_SDCard_read_sector);

static void pb_type_SDCard_files_add(void *context, const char *name, bool is_dir, uint32_t size) {
    mp_obj_t items[] = {
        mp_obj_new_str(name, strlen(name)),
        is_dir ? mp_const_none : mp_obj_new_int_from_uint(size),
    };
    mp_obj_list_append(MP_OBJ_FROM_PTR(context), mp_obj_new_tuple(MP_ARRAY_SIZE(items), items));
}

// pybricks.common.SDCard.files
//
// Returns a list of (name, size) for a folder on the card. The size is None
// for folders.
static mp_obj_t pb_type_SDCard_files(size_t n_args, const mp_obj_t *pos_args, mp_map_t *kw_args) {
    PB_PARSE_ARGS_METHOD(n_args, pos_args, kw_args,
        pb_type_SDCard_obj_t, self,
        PB_ARG_DEFAULT_QSTR(folder, ));

    (void)self;

    pbio_fat_volume_t *volume;
    pb_assert(pbio_sd_volume_get(&volume));

    mp_obj_t list = mp_obj_new_list(0, NULL);
    pbio_error_t err = pbio_fat_list(volume, mp_obj_str_get_str(folder_in), pb_type_SDCard_files_add, MP_OBJ_TO_PTR(list));
    if (err == PBIO_ERROR_INVALID_ARG) {
        // There is no such folder.
        mp_raise_OSError(MP_ENOENT);
    }
    pb_assert(err);
    return list;
}
static MP_DEFINE_CONST_FUN_OBJ_KW(pb_type_SDCard_files_obj, 1, pb_type_SDCard_files);

static const mp_rom_map_elem_t pb_type_SDCard_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR_files), MP_ROM_PTR(&pb_type_SDCard_files_obj) },
    { MP_ROM_QSTR(MP_QSTR_read_sector), MP_ROM_PTR(&pb_type_SDCard_read_sector_obj) },
    { MP_ROM_QSTR(MP_QSTR_status), MP_ROM_PTR(&pb_type_SDCard_status_obj) },
};
static MP_DEFINE_CONST_DICT(pb_type_SDCard_locals_dict, pb_type_SDCard_locals_dict_table);

MP_DEFINE_CONST_OBJ_TYPE(pb_type_SDCard,
    MP_QSTR_SDCard,
    MP_TYPE_FLAG_NONE,
    make_new, pb_type_SDCard_make_new,
    locals_dict, &pb_type_SDCard_locals_dict);

#endif // PYBRICKS_PY_COMMON_SDCARD
