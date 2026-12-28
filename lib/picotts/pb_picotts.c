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

// Voices. The lingware files are the blobs stored after the firmware, two
// per language in this order (see EV3_EXTRA_FILES in bricks/_common/common.mk).
// To add a language: add a row here and its two files to EV3_EXTRA_FILES.
static const struct {
    const char *code;
    const char *voice;
    const char *ta;
    const char *sg;
} languages[PB_PICOTTS_LANG_NUM] = {
    [PB_PICOTTS_LANG_EN] = { "en", "en", "en-GB_ta.bin", "en-GB_kh0_sg.bin" },
    [PB_PICOTTS_LANG_DE] = { "de", "de", "de-DE_ta.bin", "de-DE_gl0_sg.bin" },
};

int pb_picotts_blob_index(const char *file) {
    for (int i = 0; i < PB_PICOTTS_LANG_NUM; i++) {
        if (!strcmp(file, languages[i].ta)) {
            return 2 * i;
        }
        if (!strcmp(file, languages[i].sg)) {
            return 2 * i + 1;
        }
    }
    return -1;
}

bool pb_picotts_lang_from_code(const char *code, pb_picotts_lang_t *lang) {
    for (int i = 0; i < PB_PICOTTS_LANG_NUM; i++) {
        if (!strcmp(code, languages[i].code)) {
            *lang = (pb_picotts_lang_t)i;
            return true;
        }
    }
    return false;
}

static pico_System sys;
static bool sys_ready;
static bool voice_ready[PB_PICOTTS_LANG_NUM];

// Pico allows only one engine per system. The lingware of every language
// that has been used stays loaded; switching language replaces the engine.
static pico_Engine engine;
static pb_picotts_lang_t engine_lang;

static int pb_picotts_load_voice(pb_picotts_lang_t lang) {
    if (voice_ready[lang]) {
        return 0;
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
    voice_ready[lang] = true;
    return 0;
}

static int pb_picotts_get_engine(pb_picotts_lang_t lang, pico_Engine *out) {
    if (!sys_ready) {
        if (pico_initialize(pb_picotts_mem, PB_PICOTTS_MEM_SIZE, &sys)) {
            return PB_PICOTTS_ERR_INIT;
        }
        sys_ready = true;
    }
    if (engine && engine_lang == lang) {
        *out = engine;
        return 0;
    }
    int err = pb_picotts_load_voice(lang);
    if (err) {
        return err;
    }
    if (engine) {
        pico_disposeEngine(sys, &engine);
        engine = NULL;
    }
    if (pico_newEngine(sys, (const pico_Char *)languages[lang].voice, &engine)) {
        engine = NULL;
        return PB_PICOTTS_ERR_ENGINE;
    }
    engine_lang = lang;
    *out = engine;
    return 0;
}

int pb_picotts_synthesize(pb_picotts_lang_t lang, const char *text, int16_t *out,
    uint32_t max_samples, uint32_t *num_samples, bool (*poll)(void)) {

    *num_samples = 0;
    if (lang >= PB_PICOTTS_LANG_NUM) {
        return PB_PICOTTS_ERR_ENGINE;
    }

    pico_Engine eng;
    int err = pb_picotts_get_engine(lang, &eng);
    if (err) {
        return err;
    }
    pico_resetEngine(eng, PICO_RESET_SOFT);

    const pico_Char *p = (const pico_Char *)text;
    // Include the terminating zero, which tells Pico the text is complete.
    int32_t left = strlen(text) + 1;
    uint32_t n = 0;

    while (left > 0 && n < max_samples) {
        pico_Int16 done = 0;
        pico_Int16 chunk = left > 1000 ? 1000 : (pico_Int16)left;
        pico_putTextUtf8(eng, p, chunk, &done);
        left -= done;
        p += done;

        pico_Status status;
        do {
            int16_t buf[256];
            pico_Int16 bytes = 0, type;
            status = pico_getData(eng, buf, sizeof(buf), &bytes, &type);
            uint32_t count = bytes / 2;
            if (n + count > max_samples) {
                count = max_samples - n;
            }
            memcpy(out + n, buf, count * 2);
            n += count;
            if (poll && poll()) {
                // Stop requested: drop the rest of the text.
                pico_resetEngine(eng, PICO_RESET_SOFT);
                *num_samples = n;
                return PB_PICOTTS_ERR_ABORTED;
            }
        } while (status == PICO_STEP_BUSY && n < max_samples);
    }

    // If the buffer filled up before the text ended, stop synthesizing the
    // rest instead of computing speech that will not be played.
    if (n >= max_samples) {
        pico_resetEngine(eng, PICO_RESET_SOFT);
    }

    *num_samples = n;
    return 0;
}
