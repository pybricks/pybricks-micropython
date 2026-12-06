// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

// Playing sound files. See pbio/sound_player.h.

#include <pbio/config.h>

#if PBIO_CONFIG_SOUND_PLAYER

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pbdrv/sound.h>
#include <pbio/error.h>
#include <pbio/fat.h>
#include <pbio/os.h>
#include <pbio/sd_volume.h>
#include <pbio/sound_player.h>
#include <pbio/wav.h>

// The file is read in pieces of this size. It matches the sectors of a card,
// which lets whole sectors go straight from the card into our buffer.
#define CHUNK_SIZE 512

// How often the player tops up the buffer of the sound driver, and how many
// pieces of the file it reads at most each time. Reading a piece from a card
// takes about a millisecond during which nothing else runs, so this is kept
// small. It is still several times faster than any file plays.
#define PUMP_INTERVAL_MS 5
#define PUMP_MAX_CHUNKS 3

static struct {
    /** True while there is more of the file to hand to the driver. */
    bool playing;
    /** Where the file comes from. */
    pbio_wav_read_t read;
    void *context;
    /** Read position in the file, and sound data bytes left to read. */
    uint32_t position;
    uint32_t remaining;
    pbio_wav_decoder_t decoder;
    /** Decoded samples that the driver has not taken yet. */
    int16_t samples[CHUNK_SIZE];
    uint32_t sample_count;
    uint32_t sample_position;
    uint8_t data[CHUNK_SIZE];
    /** The file on the SD card, for pbio_sound_player_play_file(). */
    pbio_fat_file_t file;
} player;

static pbio_os_process_t pbio_sound_player_process;
static bool process_started;

/** Lets the driver play out what it has, and ends our part. */
static void end_of_file(void) {
    pbdrv_sound_stream_finish();
    player.playing = false;
}

/** Moves sound from the file to the driver until the driver has enough. */
static void pump(void) {
    for (uint32_t chunk = 0; chunk < PUMP_MAX_CHUNKS; chunk++) {
        if (!pbdrv_sound_stream_is_active()) {
            // Something else stopped the sound, such as a beep or the end of
            // the user program.
            player.playing = false;
            return;
        }

        if (player.sample_position < player.sample_count) {
            player.sample_position += pbdrv_sound_stream_write(
                player.samples + player.sample_position,
                player.sample_count - player.sample_position);
            if (player.sample_position < player.sample_count) {
                // The driver is full.
                return;
            }
        }

        if (player.remaining == 0) {
            end_of_file();
            return;
        }

        // The first piece ends at a multiple of the chunk size, so that all
        // the others are whole sectors.
        uint32_t size = CHUNK_SIZE - player.position % CHUNK_SIZE;
        if (size > player.remaining) {
            size = player.remaining;
        }
        uint32_t done;
        pbio_error_t err = player.read(player.context, player.data, size, &done);
        if (err != PBIO_SUCCESS || done == 0) {
            // The file is shorter than its header says, or it cannot be read
            // any more (card taken out). Either way this is the end.
            end_of_file();
            return;
        }
        player.position += done;
        player.remaining -= done;
        player.sample_count = pbio_wav_decoder_decode(&player.decoder, player.data, done, player.samples);
        player.sample_position = 0;
    }
}

static pbio_error_t pbio_sound_player_process_thread(pbio_os_state_t *state, void *context) {
    static pbio_os_timer_t timer;

    PBIO_OS_ASYNC_BEGIN(state);

    for (;;) {
        PBIO_OS_AWAIT_UNTIL(state, player.playing);
        while (player.playing) {
            pump();
            PBIO_OS_AWAIT_MS(state, &timer, PUMP_INTERVAL_MS);
        }
    }

    PBIO_OS_ASYNC_END(PBIO_SUCCESS);
}

pbio_error_t pbio_sound_player_play(pbio_wav_read_t read, void *context, uint16_t sample_attenuator) {
    pbio_sound_player_stop();

    pbio_wav_format_t format;
    pbio_error_t err = pbio_wav_read_header(read, context, &format);
    if (err != PBIO_SUCCESS) {
        return err;
    }

    uint32_t sample_rate = pbio_wav_decoder_init(&player.decoder, &format);
    err = pbdrv_sound_stream_start(sample_rate, sample_attenuator);
    if (err != PBIO_SUCCESS) {
        return err;
    }

    player.read = read;
    player.context = context;
    player.position = format.data_offset;
    // Some programs leave the size empty. Then the sound is the rest of the file.
    player.remaining = format.data_size ? format.data_size : UINT32_MAX;
    player.sample_count = 0;
    player.sample_position = 0;
    player.playing = true;

    if (!process_started) {
        process_started = true;
        pbio_os_process_start(&pbio_sound_player_process, pbio_sound_player_process_thread, NULL);
    }
    pbio_os_request_poll();

    return PBIO_SUCCESS;
}

static pbio_error_t read_card_file(void *context, uint8_t *buffer, uint32_t size, uint32_t *done) {
    return pbio_fat_read(context, buffer, size, done);
}

pbio_error_t pbio_sound_player_play_file(const char *path, uint16_t sample_attenuator) {
    // The file of a sound that is playing is about to be replaced.
    pbio_sound_player_stop();

    pbio_fat_volume_t *volume;
    pbio_error_t err = pbio_sd_volume_get(&volume);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    err = pbio_fat_open(volume, path, &player.file);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    return pbio_sound_player_play(read_card_file, &player.file, sample_attenuator);
}

void pbio_sound_player_stop(void) {
    if (pbio_sound_player_is_playing()) {
        player.playing = false;
        pbdrv_sound_stop();
    }
}

bool pbio_sound_player_is_playing(void) {
    // After the end of the file, the driver still plays what it has.
    return player.playing || pbdrv_sound_stream_is_active();
}

#endif // PBIO_CONFIG_SOUND_PLAYER
