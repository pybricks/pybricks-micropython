// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

// Audio files on the SD card: file list for the audio tab and a streaming
// WAV player. A pbio process reads the file and decodes it into a ring
// buffer of 16-bit samples; the PCM driver interrupt copies from the ring.

#include <pbsys/config.h>

#if PBSYS_CONFIG_AUDIO

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <pbdrv/sdcard.h>
#include <pbdrv/sound.h>
#include <pbio/audio_names.h>
#include <pbio/error.h>
#include <pbio/os.h>
#include <pbio/wav.h>

#include "ff.h"
#include "diskio.h"

#include <pbsys/audio.h>

// -----------------------------------------------------------------------------
// FatFs disk glue (read-only, one drive: the SD card)
// -----------------------------------------------------------------------------

DSTATUS disk_status(BYTE pdrv) {
    return pdrv == 0 && pbdrv_sdcard_get_block_count() ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv) {
    return pdrv == 0 && pbdrv_sdcard_init() == PBIO_SUCCESS ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv != 0) {
        return RES_PARERR;
    }
    return pbdrv_sdcard_read(sector, buff, count) == PBIO_SUCCESS ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
    if (pdrv != 0) {
        return RES_PARERR;
    }
    switch (cmd) {
        case CTRL_SYNC:
            return RES_OK;
        case GET_SECTOR_COUNT:
            *(LBA_t *)buff = pbdrv_sdcard_get_block_count();
            return RES_OK;
        case GET_SECTOR_SIZE:
            *(WORD *)buff = PBDRV_SDCARD_BLOCK_SIZE;
            return RES_OK;
        case GET_BLOCK_SIZE:
            *(DWORD *)buff = 1;
            return RES_OK;
        default:
            return RES_PARERR;
    }
}

// -----------------------------------------------------------------------------
// File list
// -----------------------------------------------------------------------------

static FATFS fs;
static char names[PBSYS_AUDIO_FILES_MAX][PBIO_AUDIO_NAMES_MAX];
static uint32_t num_names;

pbio_error_t pbsys_audio_files_scan(void) {
    num_names = 0;

    pbio_error_t err = pbdrv_sdcard_init();
    if (err != PBIO_SUCCESS) {
        // No card, or a card that cannot be used.
        return err == PBIO_ERROR_NO_DEV ? PBIO_ERROR_NO_DEV : PBIO_ERROR_FAILED;
    }
    // Mount again on every scan, so a changed card is picked up.
    if (f_mount(&fs, "", 1) != FR_OK) {
        return PBIO_ERROR_FAILED;
    }

    DIR dir;
    FILINFO info;
    if (f_opendir(&dir, "/") != FR_OK) {
        return PBIO_ERROR_FAILED;
    }
    while (num_names < PBSYS_AUDIO_FILES_MAX && f_readdir(&dir, &info) == FR_OK && info.fname[0]) {
        if (info.fattrib & (AM_DIR | AM_HID | AM_SYS)) {
            continue;
        }
        if (pbio_audio_names_is_wav(info.fname) && strlen(info.fname) < PBIO_AUDIO_NAMES_MAX) {
            strcpy(names[num_names++], info.fname);
        }
    }
    f_closedir(&dir);
    pbio_audio_names_sort(names, num_names);
    return PBIO_SUCCESS;
}

uint32_t pbsys_audio_files_count(void) {
    return num_names;
}

const char *pbsys_audio_files_name(uint32_t index) {
    return index < num_names ? names[index] : "";
}

// -----------------------------------------------------------------------------
// Streaming player
// -----------------------------------------------------------------------------

#define RING_SIZE (8192) // samples, power of two
#define START_THRESHOLD (2048) // samples buffered before playback starts
#define MAX_BLOCK_ALIGN (2048) // largest supported ADPCM block

static struct {
    FIL file;
    bool file_open;
    // Playback was requested and has not finished or been stopped.
    volatile bool active;
    // PCM output was started.
    bool started;
    // All sample data has been read from the file.
    volatile bool file_done;
    pbio_wav_info_t wav;
    uint32_t data_left;
    uint16_t attenuator;
} player;

static int16_t ring[RING_SIZE];
static volatile uint32_t ring_head; // written by the process
static volatile uint32_t ring_tail; // read by the interrupt

static uint8_t read_buf[MAX_BLOCK_ALIGN] __attribute__((aligned(4)));

static uint32_t ring_used(void) {
    return ring_head - ring_tail;
}

static uint32_t ring_free(void) {
    return RING_SIZE - 1 - ring_used();
}

// Compiler barrier: the sample must be stored before the index that
// publishes it to the interrupt (single core, so no hardware barrier).
#define RING_BARRIER() __asm__ volatile ("" ::: "memory")

static void ring_put(int16_t sample) {
    ring[ring_head & (RING_SIZE - 1)] = sample;
    RING_BARRIER();
    ring_head++;
}

// Called from the PCM interrupt.
static uint32_t player_refill(void *context, int16_t *buf, uint32_t max_samples) {
    uint32_t n = ring_used();
    if (n == 0) {
        if (player.file_done) {
            return 0; // end of playback
        }
        // Underrun: play a bit of silence and wait for more data.
        n = max_samples < 64 ? max_samples : 64;
        memset(buf, 0, n * sizeof(int16_t));
        return n;
    }
    if (n > max_samples) {
        n = max_samples;
    }
    for (uint32_t i = 0; i < n; i++) {
        buf[i] = ring[ring_tail & (RING_SIZE - 1)];
        RING_BARRIER();
        ring_tail++;
    }
    return n;
}

static void player_close(void) {
    if (player.file_open) {
        f_close(&player.file);
        player.file_open = false;
    }
}

// Reads and decodes the next chunk of the file into the ring buffer.
// Returns false when nothing more can be read (end or error).
static bool player_decode_chunk(void) {
    if (player.data_left == 0) {
        return false;
    }

    uint32_t chunk;
    uint32_t samples_needed;
    if (player.wav.format == PBIO_WAV_FORMAT_IMA_ADPCM) {
        chunk = player.wav.block_align;
        samples_needed = (chunk - 4) * 2 + 1;
    } else {
        chunk = 512;
        samples_needed = player.wav.bits_per_sample == 8 ? 512 : 256;
    }
    if (ring_free() < samples_needed) {
        return true; // try again later
    }
    if (chunk > player.data_left) {
        chunk = player.data_left;
    }

    UINT got = 0;
    if (f_read(&player.file, read_buf, chunk, &got) != FR_OK || got == 0) {
        player.data_left = 0;
        return false;
    }
    player.data_left -= got;

    if (player.wav.format == PBIO_WAV_FORMAT_IMA_ADPCM) {
        pbio_wav_info_t block = player.wav;
        block.samples = read_buf;
        block.data_size = got;
        pbio_wav_adpcm_t dec;
        pbio_wav_adpcm_init(&dec, &block);
        int16_t out[64];
        uint32_t n;
        while ((n = pbio_wav_adpcm_decode(&dec, out, 64)) > 0) {
            for (uint32_t i = 0; i < n; i++) {
                ring_put(out[i]);
            }
        }
    } else if (player.wav.bits_per_sample == 8) {
        for (uint32_t i = 0; i < got; i++) {
            ring_put((int16_t)((read_buf[i] - 128) * 256));
        }
    } else {
        for (uint32_t i = 0; i + 1 < got; i += 2) {
            ring_put((int16_t)(read_buf[i] | (read_buf[i + 1] << 8)));
        }
    }
    return player.data_left > 0;
}

static pbio_os_process_t player_process;

static pbio_error_t player_process_thread(pbio_os_state_t *state, void *context) {
    static pbio_os_timer_t timer;

    PBIO_OS_ASYNC_BEGIN(state);

    for (;;) {
        // Sleep until playback is requested (pbsys_audio_play polls us).
        PBIO_OS_AWAIT_UNTIL(state, player.active);
        PBIO_OS_AWAIT_MS(state, &timer, 2);

        if (!player.active) {
            continue;
        }

        // Fill the ring buffer, a few chunks per iteration.
        for (int i = 0; i < 8 && !player.file_done; i++) {
            if (!player_decode_chunk()) {
                if (player.data_left == 0) {
                    player.file_done = true;
                }
                break;
            }
            if (ring_free() < 1100) {
                break;
            }
        }

        if (!player.started) {
            if (ring_used() >= START_THRESHOLD || player.file_done) {
                player.started = true;
                if (pbdrv_sound_pcm_start(player.wav.sample_rate, player.attenuator, player_refill, NULL) != PBIO_SUCCESS) {
                    player.active = false;
                    player_close();
                }
            }
            continue;
        }

        // Finished, or stopped by another sound or program start. Forget
        // that output was started, so a later stop does not cut off a sound
        // that something else started in the meantime.
        if (!pbdrv_sound_pcm_is_playing()) {
            player.active = false;
            player.started = false;
            player_close();
        }
    }

    PBIO_OS_ASYNC_END(PBIO_SUCCESS);
}

// Reads the WAV header from the file, walking the chunks with seeks so that
// large metadata chunks before the sample data are no problem. On success,
// the file is positioned at the start of the sample data.
static pbio_error_t player_read_header(FIL *file, pbio_wav_info_t *info) {
    UINT got;
    uint8_t riff[12];
    if (f_read(file, riff, sizeof(riff), &got) != FR_OK || got != sizeof(riff)) {
        return PBIO_ERROR_INVALID_ARG;
    }

    // Collect "fmt " and the "data" chunk header into a compact WAV header
    // that the regular parser can check.
    uint8_t hdr[12 + 8 + 40 + 8];
    uint32_t hdr_len = 12;
    memcpy(hdr, riff, 12);
    bool have_fmt = false;

    for (int chunks = 0; chunks < 64; chunks++) {
        uint8_t ch[8];
        if (f_read(file, ch, sizeof(ch), &got) != FR_OK || got != sizeof(ch)) {
            return PBIO_ERROR_INVALID_ARG;
        }
        uint32_t size = ch[4] | (ch[5] << 8) | (ch[6] << 16) | ((uint32_t)ch[7] << 24);

        if (!memcmp(ch, "fmt ", 4) && !have_fmt) {
            uint32_t keep = size < 40 ? size : 40;
            memcpy(hdr + hdr_len, ch, 4);
            hdr[hdr_len + 4] = keep;
            hdr[hdr_len + 5] = hdr[hdr_len + 6] = hdr[hdr_len + 7] = 0;
            if (f_read(file, hdr + hdr_len + 8, keep, &got) != FR_OK || got != keep) {
                return PBIO_ERROR_INVALID_ARG;
            }
            hdr_len += 8 + keep;
            have_fmt = true;
            size -= keep;
        } else if (!memcmp(ch, "data", 4)) {
            memcpy(hdr + hdr_len, ch, 8);
            hdr_len += 8;
            uint32_t data_offset;
            return pbio_wav_parse_header(hdr, hdr_len, info, &data_offset);
        }

        // Skip the rest of the chunk (padded to an even size).
        FSIZE_t next = f_tell(file) + size + (size & 1);
        if (next > f_size(file) || f_lseek(file, next) != FR_OK) {
            return PBIO_ERROR_INVALID_ARG;
        }
    }
    return PBIO_ERROR_INVALID_ARG;
}

void pbsys_audio_init(void) {
    pbio_os_process_start(&player_process, player_process_thread, NULL);
}

pbio_error_t pbsys_audio_play(const char *name, uint16_t sample_attenuator) {
    pbsys_audio_stop();

    if (pbdrv_sdcard_init() != PBIO_SUCCESS) {
        return PBIO_ERROR_NO_DEV;
    }
    if (!fs.fs_type && f_mount(&fs, "", 1) != FR_OK) {
        return PBIO_ERROR_NO_DEV;
    }

    FRESULT fr = f_open(&player.file, name, FA_READ);
    if (fr != FR_OK) {
        // The card may have been changed since it was mounted.
        if (f_mount(&fs, "", 1) != FR_OK) {
            return PBIO_ERROR_NO_DEV;
        }
        fr = f_open(&player.file, name, FA_READ);
    }
    if (fr != FR_OK) {
        return fr == FR_NO_FILE || fr == FR_NO_PATH || fr == FR_INVALID_NAME ? PBIO_ERROR_INVALID_OP : PBIO_ERROR_NO_DEV;
    }
    player.file_open = true;

    if (player_read_header(&player.file, &player.wav) != PBIO_SUCCESS ||
        (player.wav.format == PBIO_WAV_FORMAT_IMA_ADPCM && player.wav.block_align > MAX_BLOCK_ALIGN)) {
        player_close();
        return PBIO_ERROR_INVALID_ARG;
    }
    uint32_t data_offset = f_tell(&player.file);

    // Do not read past the end of the file, even if the header claims more.
    uint32_t file_left = f_size(&player.file) - data_offset;
    player.data_left = player.wav.data_size < file_left ? player.wav.data_size : file_left;

    ring_head = ring_tail = 0;
    player.attenuator = sample_attenuator;
    player.started = false;
    player.file_done = false;
    player.active = true;
    pbio_os_request_poll();
    return PBIO_SUCCESS;
}

void pbsys_audio_stop(void) {
    // Only stop the speaker if our playback still owns it.
    if (player.active && player.started) {
        pbdrv_sound_stop();
    }
    player.active = false;
    player.started = false;
    player_close();
}

bool pbsys_audio_is_playing(void) {
    return player.active;
}

#endif // PBSYS_CONFIG_AUDIO
