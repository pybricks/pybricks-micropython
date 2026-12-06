// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

// SD card driver for the microSD slot of the EV3 (MMCSD0 of the AM1808).
//
// The driver only reads. A background process looks for a card once per
// second and starts it. Sectors are then read one at a time by polling the
// controller, without interrupts or DMA: at 25 MHz on four data lines a
// sector takes far less time to transfer than the card takes to find it.
//
// References: TI SPRUFM2 (MMC/SD controller user's guide), SD Physical Layer
// Simplified Specification, and the Linux driver davinci_mmc.c.

#include <pbdrv/config.h>

#if PBDRV_CONFIG_SDCARD_EV3

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <pbdrv/clock.h>
#include <pbdrv/sdcard.h>
#include <pbio/error.h>
#include <pbio/os.h>

#include <tiam1808/hw/hw_mmcsd.h>
#include <tiam1808/hw/hw_syscfg0_AM1808.h>
#include <tiam1808/hw/hw_types.h>
#include <tiam1808/hw/soc_AM1808.h>
#include <tiam1808/psc.h>

#include "sdcard.h"

#define REG(offset) HWREG(SOC_MMCSD_0_REGS + (offset))

// The card clock is the 150 MHz module clock divided by 2 * (CLKRT + 1).
// Cards must be started at no more than 400 kHz and all of them can then run
// at 25 MHz.
#define MODULE_CLOCK_HZ SOC_SYSCLK_2_FREQ
#define CLKRT_START (MODULE_CLOCK_HZ / (2 * 400000))
#define CLKRT_FAST (MODULE_CLOCK_HZ / (2 * 25000000) - 1)

// The controller gives up on data after this many card clocks: 100 ms.
#define DATA_TIMEOUT_CLOCKS 2500000

// Our own limits, in case the controller never reports anything.
#define COMMAND_TIMEOUT_US 5000
#define DATA_TIMEOUT_US 300000

// How long to wait for a card to finish starting, and between checks.
#define START_POLL_MS 10
#define START_POLL_COUNT 300
#define RETRY_MS 1000

// Parts of the command register next to the command number.
#define RESPONSE_NONE 0
#define RESPONSE_R1 (1 << 9)
#define RESPONSE_R2 (2 << 9)
#define RESPONSE_R3 (3 << 9)
#define RESPONSE_BUSY MMCSD_MMCCMD_BSYEXP
#define WITH_DATA MMCSD_MMCCMD_WDATX
#define WITH_START_CLOCKS MMCSD_MMCCMD_INITCK
#define PUSH_PULL MMCSD_MMCCMD_PPLEN

// SD commands.
#define CMD_GO_IDLE 0
#define CMD_ALL_SEND_CID 2
#define CMD_SEND_RELATIVE_ADDR 3
#define CMD_SELECT_CARD 7
#define CMD_SEND_IF_COND 8
#define CMD_SET_BLOCKLEN 16
#define CMD_READ_SINGLE_BLOCK 17
#define CMD_APP 55
#define ACMD_SET_BUS_WIDTH 6
#define ACMD_SEND_OP_COND 41

// Argument of CMD_SEND_IF_COND: 2.7 to 3.6 V and a pattern to echo.
#define IF_COND_PATTERN 0x1AA
// Parts of the argument and response of ACMD_SEND_OP_COND.
#define OP_COND_VOLTAGES 0x00FF8000
#define OP_COND_HIGH_CAPACITY 0x40000000
#define OP_COND_READY 0x80000000

// The controller hands over received data in pieces of this size.
#define FIFO_CHUNK 32

static struct {
    pbdrv_sdcard_info_t info;
    /** Relative card address, shifted for use as a command argument. */
    uint32_t address;
    /** Status bits that were seen while waiting for a command response. */
    uint32_t status;
} card = {
    .info.failed_command = -1,
};

static pbio_os_process_t pbdrv_sdcard_ev3_process;

/**
 * Gets the time since @p start in microseconds. The clock can briefly step
 * back by a millisecond, so the result is signed.
 */
static int32_t elapsed_us(uint32_t start) {
    return (int32_t)(pbdrv_clock_get_us() - start);
}

static void delay_us(int32_t us) {
    uint32_t start = pbdrv_clock_get_us();
    while (elapsed_us(start) < us) {
    }
}

static void remember_failure(uint32_t command, pbio_error_t err, uint32_t status) {
    card.info.failed_command = command & MMCSD_MMCCMD_CMD;
    card.info.failed_error = err;
    card.info.failed_status = status;
}

/**
 * Sends a command and waits for the response.
 *
 * @param [in]  command   Command number with the RESPONSE_ and WITH_ flags.
 * @param [in]  argument  Command argument.
 * @param [out] response  The response, for all kinds but R2.
 */
static pbio_error_t send_command(uint32_t command, uint32_t argument, uint32_t *response) {
    // Reading the status register clears it.
    (void)REG(MMCSD_MMCST0);
    REG(MMCSD_MMCARGHL) = argument;
    REG(MMCSD_MMCCMD) = command | PUSH_PULL;

    uint32_t start = pbdrv_clock_get_us();
    uint32_t status = 0;
    pbio_error_t err;

    for (;;) {
        status |= REG(MMCSD_MMCST0);
        if (status & MMCSD_MMCST0_TOUTRS) {
            err = PBIO_ERROR_TIMEDOUT;
            break;
        }
        if (status & MMCSD_MMCST0_CRCRS) {
            err = PBIO_ERROR_IO;
            break;
        }
        if (status & MMCSD_MMCST0_RSPDNE) {
            *response = REG(MMCSD_MMCRSP67);
            // Data may already be coming in, so keep what we saw.
            card.status = status;
            return PBIO_SUCCESS;
        }
        if (elapsed_us(start) > COMMAND_TIMEOUT_US) {
            err = PBIO_ERROR_TIMEDOUT;
            break;
        }
    }

    remember_failure(command, err, status);
    return err;
}

/** Sends an application command, which needs CMD_APP in front of it. */
static pbio_error_t send_app_command(uint32_t command, uint32_t argument, uint32_t *response) {
    pbio_error_t err = send_command(CMD_APP | RESPONSE_R1, card.address, response);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    return send_command(command, argument, response);
}

static void set_clock(uint32_t clkrt) {
    REG(MMCSD_MMCCLK) = clkrt;
    REG(MMCSD_MMCCLK) = clkrt | MMCSD_MMCCLK_CLKEN;
}

/** Puts the controller in its starting state: slow clock, one data line. */
static void reset_controller(void) {
    REG(MMCSD_MMCCTL) = MMCSD_MMCCTL_DATRST | MMCSD_MMCCTL_CMDRST;
    delay_us(10);

    // Polled, so no interrupts.
    REG(MMCSD_MMCIM) = 0;
    // Longest wait for a response (255 clocks), and the data timeout.
    REG(MMCSD_MMCTOR) = ((DATA_TIMEOUT_CLOCKS >> 16) << 8) | MMCSD_MMCTOR_TOR;
    REG(MMCSD_MMCTOD) = DATA_TIMEOUT_CLOCKS & MMCSD_MMCTOD_TOD_15_0;
    REG(MMCSD_MMCCLK) = CLKRT_START;

    REG(MMCSD_MMCCTL) = 0;
    set_clock(CLKRT_START);
}

/**
 * Finishes starting a card that has answered ACMD_SEND_OP_COND: gives it an
 * address, selects it, and switches to four data lines and the fast clock.
 */
static pbio_error_t finish_start(void) {
    uint32_t response;
    pbio_error_t err;

    err = send_command(CMD_ALL_SEND_CID | RESPONSE_R2, 0, &response);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    err = send_command(CMD_SEND_RELATIVE_ADDR | RESPONSE_R1, 0, &response);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    card.address = response & 0xFFFF0000;

    err = send_command(CMD_SELECT_CARD | RESPONSE_R1 | RESPONSE_BUSY, card.address, &response);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    delay_us(1000);

    err = send_app_command(ACMD_SET_BUS_WIDTH | RESPONSE_R1, 2, &response);
    if (err != PBIO_SUCCESS) {
        return err;
    }
    REG(MMCSD_MMCCTL) |= MMCSD_MMCCTL_WIDTH0_4BIT;

    // Needed by small cards. Big ones always use 512 bytes and accept this.
    err = send_command(CMD_SET_BLOCKLEN | RESPONSE_R1, PBDRV_SDCARD_SECTOR_SIZE, &response);
    if (err != PBIO_SUCCESS) {
        return err;
    }

    set_clock(CLKRT_FAST);
    return PBIO_SUCCESS;
}

/** Looks for a card, starts it, and does so again whenever reading fails. */
static pbio_error_t pbdrv_sdcard_ev3_process_thread(pbio_os_state_t *state, void *context) {
    static pbio_os_timer_t timer;
    static uint32_t tries;
    static bool modern;
    static bool answered;

    uint32_t response;
    pbio_error_t err;

    PBIO_OS_ASYNC_BEGIN(state);

    for (;;) {
        card.address = 0;
        reset_controller();
        PBIO_OS_AWAIT_MS(state, &timer, 2);

        // Without a card, the commands below get no answer and we try again
        // later. A card needs 74 clocks before the first command.
        send_command(CMD_GO_IDLE | WITH_START_CLOCKS, 0, &response);
        PBIO_OS_AWAIT_MS(state, &timer, 2);
        send_command(CMD_GO_IDLE, 0, &response);
        PBIO_OS_AWAIT_MS(state, &timer, 2);

        // Only cards made to version 2 of the specification answer this, and
        // only those can be high capacity.
        err = send_command(CMD_SEND_IF_COND | RESPONSE_R1, IF_COND_PATTERN, &response);
        modern = err == PBIO_SUCCESS && (response & 0xFFF) == IF_COND_PATTERN;

        // Ask the card to start until it says that it is ready.
        answered = false;
        for (tries = 0; tries < START_POLL_COUNT; tries++) {
            err = send_app_command(ACMD_SEND_OP_COND | RESPONSE_R3,
                OP_COND_VOLTAGES | (modern ? OP_COND_HIGH_CAPACITY : 0), &response);
            if (err != PBIO_SUCCESS) {
                break;
            }
            card.info.state = PBDRV_SDCARD_STATE_STARTING;
            if (response & OP_COND_READY) {
                answered = true;
                card.info.high_capacity = response & OP_COND_HIGH_CAPACITY;
                break;
            }
            PBIO_OS_AWAIT_MS(state, &timer, START_POLL_MS);
        }

        if (answered && finish_start() == PBIO_SUCCESS) {
            card.info.generation++;
            card.info.state = PBDRV_SDCARD_STATE_READY;
            // Reading sets the state back when it fails.
            PBIO_OS_AWAIT_UNTIL(state, card.info.state != PBDRV_SDCARD_STATE_READY);
        } else {
            card.info.state = PBDRV_SDCARD_STATE_NO_CARD;
            PBIO_OS_AWAIT_MS(state, &timer, RETRY_MS);
        }
    }

    PBIO_OS_ASYNC_END(PBIO_SUCCESS);
}

/** Takes the data of one sector from the controller. */
static pbio_error_t receive_sector(uint8_t *buffer) {
    uint32_t start = pbdrv_clock_get_us();
    uint32_t status = card.status;
    uint32_t received = 0;

    for (;;) {
        bool done = status & MMCSD_MMCST0_DATDNE;
        uint32_t count = 0;

        if (status & MMCSD_MMCST0_TOUTRD) {
            remember_failure(CMD_READ_SINGLE_BLOCK, PBIO_ERROR_TIMEDOUT, status);
            return PBIO_ERROR_TIMEDOUT;
        }
        if (status & MMCSD_MMCST0_CRCRD) {
            remember_failure(CMD_READ_SINGLE_BLOCK, PBIO_ERROR_IO, status);
            return PBIO_ERROR_IO;
        }

        // The controller says when a chunk is ready, but only once, so a
        // second chunk that came in meanwhile shows up as a full FIFO (which
        // also pauses the card clock, so nothing is lost). When the transfer
        // is done, everything that is left can be taken.
        if ((status & MMCSD_MMCST0_DRRDY) || (REG(MMCSD_MMCST1) & MMCSD_MMCST1_FIFOFUL)) {
            count = FIFO_CHUNK;
        } else if (done) {
            count = PBDRV_SDCARD_SECTOR_SIZE;
        }
        status &= ~MMCSD_MMCST0_DRRDY;

        if (count > PBDRV_SDCARD_SECTOR_SIZE - received) {
            count = PBDRV_SDCARD_SECTOR_SIZE - received;
        }
        for (uint32_t i = 0; i < count; i += 4) {
            uint32_t word = REG(MMCSD_MMCDRR);
            memcpy(buffer + received, &word, 4);
            received += 4;
        }

        if (done && received == PBDRV_SDCARD_SECTOR_SIZE) {
            return PBIO_SUCCESS;
        }
        if (elapsed_us(start) > DATA_TIMEOUT_US) {
            remember_failure(CMD_READ_SINGLE_BLOCK, PBIO_ERROR_TIMEDOUT, status);
            return PBIO_ERROR_TIMEDOUT;
        }

        status |= REG(MMCSD_MMCST0);
    }
}

pbio_error_t pbdrv_sdcard_read_sector(uint32_t lba, uint8_t *buffer) {
    if (card.info.state != PBDRV_SDCARD_STATE_READY) {
        return PBIO_ERROR_NO_DEV;
    }

    // Small cards are addressed in bytes, big ones in sectors.
    uint32_t address = lba;
    if (!card.info.high_capacity) {
        if (lba > UINT32_MAX / PBDRV_SDCARD_SECTOR_SIZE) {
            return PBIO_ERROR_INVALID_ARG;
        }
        address = lba * PBDRV_SDCARD_SECTOR_SIZE;
    }

    REG(MMCSD_MMCBLEN) = PBDRV_SDCARD_SECTOR_SIZE;
    REG(MMCSD_MMCNBLK) = 1;
    // Empty the FIFO and set it to receive, in chunks of FIFO_CHUNK bytes,
    // four bytes per access.
    REG(MMCSD_MMCFIFOCTL) = MMCSD_MMCFIFOCTL_FIFORST;
    REG(MMCSD_MMCFIFOCTL) = 0;

    uint32_t response;
    pbio_error_t err = send_command(CMD_READ_SINGLE_BLOCK | RESPONSE_R1 | WITH_DATA, address, &response);
    if (err == PBIO_SUCCESS) {
        err = receive_sector(buffer);
    }

    if (err != PBIO_SUCCESS) {
        // The card may be gone or confused. Start over in the background.
        card.info.state = PBDRV_SDCARD_STATE_NO_CARD;
        pbio_os_request_poll();
    }
    return err;
}

void pbdrv_sdcard_get_info(pbdrv_sdcard_info_t *info) {
    *info = card.info;
}

void pbdrv_sdcard_init(void) {
    PSCModuleControl(SOC_PSC_0_REGS, HW_PSC_MMCSD0, PSC_POWERDOMAIN_ALWAYS_ON, PSC_MDCTL_NEXT_ENABLE);

    // Connect the clock, command and four data pins to the controller. They
    // are not used for anything else on the EV3.
    const uint32_t mask =
        SYSCFG_PINMUX10_PINMUX10_3_0 | SYSCFG_PINMUX10_PINMUX10_7_4 |
        SYSCFG_PINMUX10_PINMUX10_11_8 | SYSCFG_PINMUX10_PINMUX10_15_12 |
        SYSCFG_PINMUX10_PINMUX10_19_16 | SYSCFG_PINMUX10_PINMUX10_23_20;
    const uint32_t mode =
        (SYSCFG_PINMUX10_PINMUX10_3_0_MMCSD0_CLK << SYSCFG_PINMUX10_PINMUX10_3_0_SHIFT) |
        (SYSCFG_PINMUX10_PINMUX10_7_4_MMCSD0_CMD << SYSCFG_PINMUX10_PINMUX10_7_4_SHIFT) |
        (SYSCFG_PINMUX10_PINMUX10_11_8_MMCSD0_DAT0 << SYSCFG_PINMUX10_PINMUX10_11_8_SHIFT) |
        (SYSCFG_PINMUX10_PINMUX10_15_12_MMCSD0_DAT1 << SYSCFG_PINMUX10_PINMUX10_15_12_SHIFT) |
        (SYSCFG_PINMUX10_PINMUX10_19_16_MMCSD0_DAT2 << SYSCFG_PINMUX10_PINMUX10_19_16_SHIFT) |
        (SYSCFG_PINMUX10_PINMUX10_23_20_MMCSD0_DAT3 << SYSCFG_PINMUX10_PINMUX10_23_20_SHIFT);
    HWREG(SOC_SYSCFG_0_REGS + SYSCFG0_PINMUX(10)) =
        (HWREG(SOC_SYSCFG_0_REGS + SYSCFG0_PINMUX(10)) & ~mask) | mode;

    pbio_os_process_start(&pbdrv_sdcard_ev3_process, pbdrv_sdcard_ev3_process_thread, NULL);
}

#endif // PBDRV_CONFIG_SDCARD_EV3
