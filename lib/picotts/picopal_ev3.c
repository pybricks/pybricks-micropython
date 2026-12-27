// SPDX-License-Identifier: Apache-2.0
// Copyright (C) 2008-2009 SVOX AG, Baslerstr. 30, 8048 Zuerich, Switzerland
// Copyright (c) 2026 The Pybricks Authors
//
// Platform abstraction for Pico TTS on Pybricks (bare metal, no file system).
// Based on picopal.c from Pico TTS. The lingware "files" are blobs that were
// stored in flash after the firmware and loaded into RAM at boot; writing
// files is not supported.

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "picodefs.h"
#include "picopal.h"

#include <pbdrv/block_device.h>

typedef struct {
    const char *name;
    // Index of the blob given to make_bootable_image.py --extra.
    uint32_t blob;
} pb_picotts_resource_t;

// Must match the order of EV3_EXTRA_FILES in bricks/_common/common.mk.
static const pb_picotts_resource_t resources[] = {
    { "de-DE_ta.bin", 0 },
    { "de-DE_gl0_sg.bin", 1 },
    { "en-GB_ta.bin", 2 },
    { "en-GB_kh0_sg.bin", 3 },
};

typedef struct {
    const uint8_t *data;
    uint32_t size;
    uint32_t pos;
    bool in_use;
} pb_picotts_file_t;

static pb_picotts_file_t files[4];

static uint32_t file_size(pb_picotts_file_t *f) {
    return f->size;
}

/* strings */

picopal_int32 picopal_atoi(const picopal_char *s) {
    picopal_int32 sign = 1, v = 0;
    while (*s == ' ') {
        s++;
    }
    if (*s == '-' || *s == '+') {
        sign = *s++ == '-' ? -1 : 1;
    }
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s++ - '0');
    }
    return sign * v;
}

picopal_int32 picopal_strcmp(const picopal_char *a, const picopal_char *b) {
    return strcmp((const char *)a, (const char *)b);
}

picopal_int32 picopal_strncmp(const picopal_char *a, const picopal_char *b, picopal_objsize_t siz) {
    return strncmp((const char *)a, (const char *)b, siz);
}

picopal_objsize_t picopal_strlen(const picopal_char *s) {
    return strlen((const char *)s);
}

picopal_char *picopal_strchr(const picopal_char *s, picopal_char c) {
    return (picopal_char *)strchr((const char *)s, c);
}

picopal_char *picopal_strstr(const picopal_char *s, const picopal_char *substr) {
    size_t n = strlen((const char *)substr);
    for (; *s; s++) {
        if (!strncmp((const char *)s, (const char *)substr, n)) {
            return (picopal_char *)s;
        }
    }
    return n ? NULL : (picopal_char *)s;
}

picopal_char *picopal_strcpy(picopal_char *d, const picopal_char *s) {
    return (picopal_char *)strcpy((char *)d, (const char *)s);
}

picopal_char *picopal_strcat(picopal_char *dest, const picopal_char *src) {
    return (picopal_char *)strcat((char *)dest, (const char *)src);
}

picopal_objsize_t picopal_strlcpy(picopal_char *dst, const picopal_char *src, picopal_objsize_t siz) {
    picopal_char *d = dst;
    const picopal_char *s = src;
    picopal_objsize_t n = siz;

    if (n != 0) {
        while (--n != 0) {
            if ((*(d++) = *(s++)) == NULLC) {
                break;
            }
        }
    }
    if (n == 0) {
        if (siz != 0) {
            *d = NULLC;
        }
        while (*(s++)) {
        }
    }
    return s - src - 1;
}

picopal_int16 picopal_sprintf(picopal_char *dst, const picopal_char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    // Callers only format short numbers and characters.
    int i = vsnprintf((char *)dst, 64, (const char *)fmt, args);
    va_end(args);
    return (picopal_int16)i;
}

picopal_objsize_t picopal_vslprintf(picopal_char *dst, picopal_objsize_t siz, const picopal_char *fmt, va_list args) {
    picopal_char buf[21];
    picopal_char *d = dst;
    const picopal_char *f = fmt;
    picopal_char *b;
    picopal_objsize_t len, nnew, n = siz;
    picopal_objsize_t i = 0;

    if (!f) {
        f = (picopal_char *)"";
    }
    while (*f) {
        if (*f == '%') {
            switch (*(++f)) {
                case 'i':
                    f++;
                    picopal_sprintf(buf, (picopal_char *)"%i", va_arg(args, int));
                    b = buf;
                    break;
                case 'c':
                    f++;
                    picopal_sprintf(buf, (picopal_char *)"%c", va_arg(args, int));
                    b = buf;
                    break;
                case 's':
                    f++;
                    b = (picopal_char *)va_arg(args, char *);
                    break;
                default:
                    if (n > 0) {
                        (*d++) = '%';
                        n--;
                    }
                    i++;
                    b = NULL;
                    break;
            }
            if (b) {
                len = picopal_strlcpy(d, b, n);
                i += len;
                nnew = (n > len) ? n - len : 0;
                d += (n - nnew);
                n = nnew;
            }
        } else {
            if (n) {
                (*d++) = (*f);
                n--;
            }
            i++;
            f++;
        }
    }
    return i;
}

picopal_objsize_t picopal_slprintf(picopal_char *dst, picopal_objsize_t siz, const picopal_char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    picopal_objsize_t i = picopal_vslprintf(dst, siz, fmt, args);
    va_end(args);
    return i;
}

void *picopal_mem_copy(const void *src, void *dst, picopal_objsize_t length) {
    return memmove(dst, src, length);
}

void *picopal_mem_set(void *dest, picopal_uint8 byte_val, picopal_objsize_t length) {
    return memset(dest, byte_val, length);
}

/* math: single precision is good enough for synthesis */

float sinf(float);
float cosf(float);
float sqrtf(float);
float expf(float);

// Pico calls these libm functions directly. The firmware only has the
// single precision versions, which are accurate enough here.
double sqrt(double x) {
    return sqrtf((float)x);
}

double exp(double x) {
    return expf((float)x);
}

picopal_double picopal_cos(const picopal_double cos_arg) {
    return cosf((float)cos_arg);
}

picopal_double picopal_sin(const picopal_double sin_arg) {
    return sinf((float)sin_arg);
}

picopal_double picopal_fabs(const picopal_double fabs_arg) {
    return fabs_arg < 0 ? -fabs_arg : fabs_arg;
}

picopal_double picopal_quick_exp(const picopal_double y) {
    union {
        picopal_double d;
        struct {
            picopal_int32 j, i; // little endian
        } n;
    } eco;
    eco.n.j = 0;
    eco.n.i = (picopal_int32)(1512775.3951951856938297995605697f * y) + 1072632447;
    return eco.d;
}

/* files: read-only access to linked resources */

picopal_char picopal_eol(void) {
    return '\n';
}

picopal_File picopal_fopen(picopal_char filename[], picopal_access_mode mode) {
    if (mode != PICOPAL_BINARY_READ && mode != PICOPAL_TEXT_READ) {
        return NULL;
    }
    // Match on the file name, ignoring any directory part.
    const char *name = (const char *)filename;
    const char *slash = strchr(name, '/');
    while (slash) {
        name = slash + 1;
        slash = strchr(name, '/');
    }
    for (size_t r = 0; r < sizeof(resources) / sizeof(resources[0]); r++) {
        if (strcmp(name, resources[r].name)) {
            continue;
        }
        const uint8_t *data;
        uint32_t size;
        if (!pbdrv_block_device_get_extra(resources[r].blob, &data, &size)) {
            return NULL;
        }
        for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
            if (!files[i].in_use) {
                files[i] = (pb_picotts_file_t) { .data = data, .size = size, .pos = 0, .in_use = true };
                return (picopal_File)&files[i];
            }
        }
    }
    return NULL;
}

picopal_File picopal_get_fnil(void) {
    return NULL;
}

picopal_int8 picopal_is_fnil(picopal_File f) {
    return f == NULL;
}

pico_status_t picopal_fflush(picopal_File f) {
    return PICO_OK;
}

pico_status_t picopal_fclose(picopal_File f) {
    if (f) {
        ((pb_picotts_file_t *)f)->in_use = false;
    }
    return PICO_OK;
}

picopal_uint32 picopal_flength(picopal_File stream) {
    return file_size((pb_picotts_file_t *)stream);
}

picopal_uint8 picopal_feof(picopal_File stream) {
    pb_picotts_file_t *f = (pb_picotts_file_t *)stream;
    return f->pos >= file_size(f);
}

pico_status_t picopal_fseek(picopal_File stream, picopal_uint32 offset, picopal_int8 seekmode) {
    pb_picotts_file_t *f = (pb_picotts_file_t *)stream;
    uint32_t base = seekmode == PICOPAL_SEEK_CUR ? f->pos : seekmode == PICOPAL_SEEK_END ? file_size(f) : 0;
    uint32_t pos = base + offset;
    if (pos > file_size(f)) {
        return PICO_EOF;
    }
    f->pos = pos;
    return PICO_OK;
}

pico_status_t picopal_fget_char(picopal_File stream, picopal_char *ch) {
    pb_picotts_file_t *f = (pb_picotts_file_t *)stream;
    if (f->pos >= file_size(f)) {
        return PICO_EOF;
    }
    *ch = f->data[f->pos++];
    return PICO_OK;
}

picopal_objsize_t picopal_fread_bytes(picopal_File stream, void *ptr, picopal_objsize_t objsize, picopal_uint32 nobj) {
    pb_picotts_file_t *f = (pb_picotts_file_t *)stream;
    uint32_t avail = (file_size(f) - f->pos) / objsize;
    if (nobj > avail) {
        nobj = avail;
    }
    memcpy(ptr, f->data + f->pos, nobj * objsize);
    f->pos += nobj * objsize;
    return nobj;
}

picopal_objsize_t picopal_fwrite_bytes(picopal_File f, void *ptr, picopal_objsize_t objsize, picopal_uint32 nobj) {
    return 0;
}

pico_status_t picopal_fput_char(picopal_File f, picopal_char ch) {
    return PICO_EOF;
}

pico_status_t picopal_remove(picopal_char filename[]) {
    return PICO_EOF;
}

pico_status_t picopal_rename(picopal_char oldname[], picopal_char newname[]) {
    return PICO_EOF;
}

/* no memory protection on this platform */

void *picopal_mpr_alloc(picopal_objsize_t size) {
    return NULL;
}

void picopal_mpr_free(void **p) {
}

pico_status_t picopal_mpr_protect(void *addr, picopal_objsize_t len, picopal_int16 prot) {
    return PICO_OK;
}

void picopal_get_timer(picopal_uint32 *sec, picopal_uint32 *usec) {
    *sec = 0;
    *usec = 0;
}
