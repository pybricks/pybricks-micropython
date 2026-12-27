// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors
//
// Small wrapper around Pico TTS: loads a language on first use and
// synthesizes text into 16 kHz signed 16-bit samples.

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "picoapi.h"
#include "pb_picotts.h"

// Working memory for Pico: per language about 1.1 MB of lingware plus about
// 1.4 MB for its engine (Android uses 2.5 MB for one language).
#define PB_PICOTTS_MEM_SIZE (8 * 1024 * 1024)
static char pb_picotts_mem[PB_PICOTTS_MEM_SIZE] __attribute__((aligned(8), section(".bigbuf")));

static const struct {
    const char *voice;
    const char *ta;
    const char *sg;
} languages[PB_PICOTTS_LANG_NUM] = {
    [PB_PICOTTS_LANG_DE] = { "de", "de-DE_ta.bin", "de-DE_gl0_sg.bin" },
    [PB_PICOTTS_LANG_EN] = { "en", "en-GB_ta.bin", "en-GB_kh0_sg.bin" },
};

static pico_System sys;
static bool sys_ready;
static pico_Engine engines[PB_PICOTTS_LANG_NUM];

static int pb_picotts_get_engine(pb_picotts_lang_t lang, pico_Engine *engine) {
    if (engines[lang]) {
        *engine = engines[lang];
        return 0;
    }
    if (!sys_ready) {
        if (pico_initialize(pb_picotts_mem, PB_PICOTTS_MEM_SIZE, &sys)) {
            return PB_PICOTTS_ERR_INIT;
        }
        sys_ready = true;
    }

    pico_Resource ta, sg;
    pico_Retstring name;
    const pico_Char *voice = (const pico_Char *)languages[lang].voice;

    if (pico_loadResource(sys, (const pico_Char *)languages[lang].ta, &ta)) {
        return PB_PICOTTS_ERR_NO_DATA;
    }
    if (pico_loadResource(sys, (const pico_Char *)languages[lang].sg, &sg)) {
        pico_unloadResource(sys, &ta);
        return PB_PICOTTS_ERR_NO_DATA;
    }
    if (pico_createVoiceDefinition(sys, voice)) {
        return PB_PICOTTS_ERR_VOICE;
    }
    pico_getResourceName(sys, ta, (char *)name);
    pico_addResourceToVoiceDefinition(sys, voice, (const pico_Char *)name);
    pico_getResourceName(sys, sg, (char *)name);
    pico_addResourceToVoiceDefinition(sys, voice, (const pico_Char *)name);
    if (pico_newEngine(sys, voice, &engines[lang])) {
        engines[lang] = NULL;
        return PB_PICOTTS_ERR_ENGINE;
    }
    *engine = engines[lang];
    return 0;
}

int pb_picotts_synthesize(pb_picotts_lang_t lang, const char *text, int16_t *out,
    uint32_t max_samples, uint32_t *num_samples, void (*poll)(void)) {

    *num_samples = 0;
    if (lang >= PB_PICOTTS_LANG_NUM) {
        return PB_PICOTTS_ERR_ENGINE;
    }

    pico_Engine engine;
    int err = pb_picotts_get_engine(lang, &engine);
    if (err) {
        return err;
    }
    pico_resetEngine(engine, PICO_RESET_SOFT);

    const pico_Char *p = (const pico_Char *)text;
    // Include the terminating zero, which tells Pico the text is complete.
    int32_t left = strlen(text) + 1;
    uint32_t n = 0;

    while (left > 0) {
        pico_Int16 done = 0;
        pico_Int16 chunk = left > 1000 ? 1000 : (pico_Int16)left;
        pico_putTextUtf8(engine, p, chunk, &done);
        left -= done;
        p += done;

        pico_Status status;
        do {
            int16_t buf[256];
            pico_Int16 bytes = 0, type;
            status = pico_getData(engine, buf, sizeof(buf), &bytes, &type);
            uint32_t count = bytes / 2;
            if (n + count > max_samples) {
                count = max_samples - n;
            }
            memcpy(out + n, buf, count * 2);
            n += count;
            if (poll) {
                poll();
            }
        } while (status == PICO_STEP_BUSY);
    }

    *num_samples = n;
    return 0;
}
