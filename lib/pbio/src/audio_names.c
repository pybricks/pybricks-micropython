// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <pbio/audio_names.h>

static char lower(char c) {
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

static int compare_nocase(const char *a, const char *b) {
    while (*a && lower(*a) == lower(*b)) {
        a++;
        b++;
    }
    return (unsigned char)lower(*a) - (unsigned char)lower(*b);
}

/**
 * Tells whether @p name is a WAV file name (".wav" in any case, at least
 * one character before it, not a macOS "._" resource file).
 */
bool pbio_audio_names_is_wav(const char *name) {
    size_t len = strlen(name);
    if (len < 5 || name[0] == '.') {
        return false;
    }
    const char *ext = name + len - 4;
    return ext[0] == '.' && lower(ext[1]) == 'w' && lower(ext[2]) == 'a' && lower(ext[3]) == 'v';
}

/**
 * Sorts names alphabetically, ignoring case (insertion sort, small lists).
 */
void pbio_audio_names_sort(char (*names)[PBIO_AUDIO_NAMES_MAX], uint32_t n) {
    char tmp[PBIO_AUDIO_NAMES_MAX];
    for (uint32_t i = 1; i < n; i++) {
        uint32_t j = i;
        memcpy(tmp, names[i], PBIO_AUDIO_NAMES_MAX);
        while (j > 0 && compare_nocase(names[j - 1], tmp) > 0) {
            memcpy(names[j], names[j - 1], PBIO_AUDIO_NAMES_MAX);
            j--;
        }
        memcpy(names[j], tmp, PBIO_AUDIO_NAMES_MAX);
    }
}

/**
 * Makes a display name: drops ".wav" and clips to @p max_chars, marking
 * clipped names with a trailing "~". @p out holds at least max_chars + 1.
 */
void pbio_audio_names_clip(const char *name, char *out, uint32_t max_chars) {
    size_t len = strlen(name);
    if (pbio_audio_names_is_wav(name)) {
        len -= 4;
    }
    if (len <= max_chars) {
        memcpy(out, name, len);
        out[len] = '\0';
        return;
    }
    memcpy(out, name, max_chars - 1);
    out[max_chars - 1] = '~';
    out[max_chars] = '\0';
}
