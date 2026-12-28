// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The Pybricks Authors

// Read-only SD card driver for the EV3 (TI AM1808 MMCSD0, DaVinci-style
// controller). Polled, 1-bit bus. Good enough for streaming audio.

#include <pbdrv/config.h>

#if PBDRV_CONFIG_SDCARD_EV3

#include <stdbool.h>
#include <stdint.h>

#include <pbdrv/clock.h>
#include <pbdrv/gpio.h>
#include <pbdrv/sdcard.h>
#include <pbio/error.h>

#include <tiam1808/hw/hw_mmcsd.h>
#include <tiam1808/hw/hw_syscfg0_AM1808.h>
#include <tiam1808/hw/hw_types.h>
#include <tiam1808/hw/soc_AM1808.h>
#include <tiam1808/psc.h>

#include "../gpio/gpio_ev3.h"

#define MMC_BASE SOC_MMCSD_0_REGS
#define MMC_REG(r) HWREG(MMC_BASE + (r))

// Module clock is SYSCLK2. Card clock = module / (2 * (CLKRT + 1)).
#define MMC_MODULE_FREQ (SOC_SYSCLK_2_FREQ)
// CLKRT is rounded so the card clock never exceeds the target.
#define MMC_CLKRT(f) ((MMC_MODULE_FREQ + 2 * (f) - 1) / (2 * (f)) - 1)
#define MMC_CLKRT_400K MMC_CLKRT(400000)
#define MMC_CLKRT_25M MMC_CLKRT(25000000)

#define MMC_CMD_TIMEOUT_MS (100)
#define MMC_DATA_TIMEOUT_MS (500)
#define MMC_INIT_TIMEOUT_MS (1000)

// Response formats for MMCCMD.RSPFMT.
#define RSP_NONE (0)
#define RSP_R1 (1) // also R3, R6, R7 (48-bit)
#define RSP_R2 (2) // 136-bit
#define RSP_R3 (3)

// Pins: MMCSD0 DAT3..DAT0, CMD, CLK on PINMUX10[23:0], function 2 each
// (same as ev3dev's mmc0_pins).
#define MMC_PINMUX10_MASK (0x00FFFFFFu)
#define MMC_PINMUX10_VALUE (0x00222222u)

// Card detect switch: GP5[14] (Linux GPIO 94), low when a card is inserted.
static const pbdrv_gpio_t pin_card_detect = PBDRV_GPIO_EV3_PIN(11, 7, 4, 5, 14);

static struct {
    bool hw_ready;
    bool card_ready;
    bool high_capacity;
    uint32_t rca;
    uint32_t blocks;
} sd;

bool pbdrv_sdcard_is_present(void) {
    return pbdrv_gpio_input(&pin_card_detect) == 0;
}

uint32_t pbdrv_sdcard_get_block_count(void) {
    return sd.card_ready ? sd.blocks : 0;
}

static void mmc_set_clock(uint32_t clkrt) {
    MMC_REG(MMCSD_MMCCLK) &= ~MMCSD_MMCCLK_CLKEN;
    MMC_REG(MMCSD_MMCCLK) = (clkrt & MMCSD_MMCCLK_CLKRT) | MMCSD_MMCCLK_CLKEN;
}

static void mmc_hw_init(void) {
    if (sd.hw_ready) {
        return;
    }
    PSCModuleControl(SOC_PSC_0_REGS, HW_PSC_MMCSD0, PSC_POWERDOMAIN_ALWAYS_ON, PSC_MDCTL_NEXT_ENABLE);
    uint32_t mux = HWREG(SOC_SYSCFG_0_REGS + SYSCFG0_PINMUX(10));
    HWREG(SOC_SYSCFG_0_REGS + SYSCFG0_PINMUX(10)) = (mux & ~MMC_PINMUX10_MASK) | MMC_PINMUX10_VALUE;
    sd.hw_ready = true;
}

static void mmc_reset_controller(void) {
    // Hold command and data logic in reset while configuring.
    MMC_REG(MMCSD_MMCCTL) = MMCSD_MMCCTL_CMDRST | MMCSD_MMCCTL_DATRST;
    mmc_set_clock(MMC_CLKRT_400K);
    MMC_REG(MMCSD_MMCTOR) = 0x1FFF; // response timeout max, data timeout bits
    MMC_REG(MMCSD_MMCTOD) = 0xFFFF;
    MMC_REG(MMCSD_MMCIM) = 0;
    // 1-bit bus, release reset.
    MMC_REG(MMCSD_MMCCTL) = 0;
}

// Sends a command and waits for the response. Returns the first response
// word (48-bit) and optionally all four (136-bit) in resp.
static pbio_error_t mmc_cmd(uint32_t cmd, uint32_t arg, uint32_t rsp, uint32_t flags, uint32_t *resp) {
    // Reading MMCST0 clears it.
    (void)MMC_REG(MMCSD_MMCST0);

    MMC_REG(MMCSD_MMCARGHL) = arg;
    MMC_REG(MMCSD_MMCCMD) = (cmd & MMCSD_MMCCMD_CMD) | (rsp << 9) | flags;

    uint32_t start = pbdrv_clock_get_ms();
    for (;;) {
        uint32_t st = MMC_REG(MMCSD_MMCST0);
        if (st & MMCSD_MMCST0_TOUTRS) {
            return PBIO_ERROR_TIMEDOUT;
        }
        if (st & MMCSD_MMCST0_CRCRS && rsp != RSP_R3) {
            return PBIO_ERROR_IO;
        }
        if (rsp == RSP_NONE ? (st & MMCSD_MMCST0_RSPDNE) || pbdrv_clock_get_ms() - start > 2 : (st & MMCSD_MMCST0_RSPDNE)) {
            break;
        }
        if (pbdrv_clock_get_ms() - start > MMC_CMD_TIMEOUT_MS) {
            return PBIO_ERROR_TIMEDOUT;
        }
    }

    if (resp) {
        if (rsp == RSP_R2) {
            // resp[0] holds bits 127..96, like Linux davinci_mmc.
            resp[0] = MMC_REG(MMCSD_MMCRSP67);
            resp[1] = MMC_REG(MMCSD_MMCRSP45);
            resp[2] = MMC_REG(MMCSD_MMCRSP23);
            resp[3] = MMC_REG(MMCSD_MMCRSP01);
        } else {
            resp[0] = MMC_REG(MMCSD_MMCRSP67);
        }
    }
    return PBIO_SUCCESS;
}

// Waits until the card is no longer busy (after R1b commands).
static pbio_error_t mmc_wait_not_busy(void) {
    uint32_t start = pbdrv_clock_get_ms();
    while (MMC_REG(MMCSD_MMCST1) & MMCSD_MMCST1_BUSY) {
        if (pbdrv_clock_get_ms() - start > MMC_DATA_TIMEOUT_MS) {
            return PBIO_ERROR_TIMEDOUT;
        }
    }
    return PBIO_SUCCESS;
}

static pbio_error_t sd_card_init(void) {
    uint32_t resp[4];
    pbio_error_t err;

    sd.card_ready = false;
    mmc_reset_controller();

    // CMD0 with 80 initialization clocks.
    mmc_cmd(0, 0, RSP_NONE, MMCSD_MMCCMD_INITCK, NULL);

    // CMD8: check voltage. No response means an SD v1 card.
    bool v2 = mmc_cmd(8, 0x1AA, RSP_R1, 0, resp) == PBIO_SUCCESS && (resp[0] & 0xFFF) == 0x1AA;

    // ACMD41 until ready, asking for high capacity on v2 cards.
    uint32_t start = pbdrv_clock_get_ms();
    for (;;) {
        err = mmc_cmd(55, 0, RSP_R1, 0, resp);
        if (err != PBIO_SUCCESS) {
            return err;
        }
        err = mmc_cmd(41, v2 ? 0x40FF8000 : 0x00FF8000, RSP_R3, 0, resp);
        if (err != PBIO_SUCCESS) {
            return err;
        }
        if (resp[0] & 0x80000000) {
            sd.high_capacity = v2 && (resp[0] & 0x40000000);
            break;
        }
        if (pbdrv_clock_get_ms() - start > MMC_INIT_TIMEOUT_MS) {
            return PBIO_ERROR_TIMEDOUT;
        }
    }

    // CMD2: CID (ignored), CMD3: relative address.
    if ((err = mmc_cmd(2, 0, RSP_R2, 0, resp)) != PBIO_SUCCESS) {
        return err;
    }
    if ((err = mmc_cmd(3, 0, RSP_R1, 0, resp)) != PBIO_SUCCESS) {
        return err;
    }
    sd.rca = resp[0] & 0xFFFF0000;

    // CMD9: CSD for the capacity.
    if ((err = mmc_cmd(9, sd.rca, RSP_R2, 0, resp)) != PBIO_SUCCESS) {
        return err;
    }
    if ((resp[0] >> 30) == 1) {
        // CSD v2: C_SIZE in bits 69..48, capacity = (C_SIZE + 1) * 512 KiB.
        uint32_t c_size = ((resp[1] & 0x3F) << 16) | (resp[2] >> 16);
        sd.blocks = (c_size + 1) * 1024;
    } else {
        // CSD v1: READ_BL_LEN 83..80, C_SIZE 73..62, C_SIZE_MULT 49..47.
        uint32_t read_bl_len = (resp[1] >> 16) & 0xF;
        uint32_t c_size = ((resp[1] & 0x3FF) << 2) | (resp[2] >> 30);
        uint32_t mult = (resp[2] >> 15) & 0x7;
        sd.blocks = ((c_size + 1) << (mult + 2)) << read_bl_len >> 9;
    }

    // CMD7: select the card (R1b).
    if ((err = mmc_cmd(7, sd.rca, RSP_R1, MMCSD_MMCCMD_BSYEXP, resp)) != PBIO_SUCCESS) {
        return err;
    }
    if ((err = mmc_wait_not_busy()) != PBIO_SUCCESS) {
        return err;
    }

    // Standard capacity cards: 512-byte blocks.
    if (!sd.high_capacity && (err = mmc_cmd(16, PBDRV_SDCARD_BLOCK_SIZE, RSP_R1, 0, resp)) != PBIO_SUCCESS) {
        return err;
    }

    mmc_set_clock(MMC_CLKRT_25M);
    sd.card_ready = true;
    return PBIO_SUCCESS;
}

pbio_error_t pbdrv_sdcard_init(void) {
    mmc_hw_init();
    if (!pbdrv_sdcard_is_present()) {
        sd.card_ready = false;
        return PBIO_ERROR_NO_DEV;
    }
    if (sd.card_ready) {
        return PBIO_SUCCESS;
    }
    pbio_error_t err = sd_card_init();
    if (err != PBIO_SUCCESS) {
        sd.card_ready = false;
    }
    return err;
}

static pbio_error_t sd_read_block(uint32_t lba, uint8_t *buf) {
    uint32_t resp;

    MMC_REG(MMCSD_MMCBLEN) = PBDRV_SDCARD_BLOCK_SIZE;
    MMC_REG(MMCSD_MMCNBLK) = 1;
    // Reset FIFO, then read direction, 4-byte access, 128-bit threshold.
    MMC_REG(MMCSD_MMCFIFOCTL) = MMCSD_MMCFIFOCTL_FIFORST;
    MMC_REG(MMCSD_MMCFIFOCTL) = 0;

    pbio_error_t err = mmc_cmd(17, sd.high_capacity ? lba : lba * PBDRV_SDCARD_BLOCK_SIZE, RSP_R1,
        MMCSD_MMCCMD_WDATX | MMCSD_MMCCMD_DCLR, &resp);
    if (err != PBIO_SUCCESS) {
        return err;
    }

    uint32_t *out = (uint32_t *)buf;
    uint32_t words = 0;
    uint32_t start = pbdrv_clock_get_ms();
    while (words < PBDRV_SDCARD_BLOCK_SIZE / 4) {
        uint32_t st = MMC_REG(MMCSD_MMCST0);
        if (st & (MMCSD_MMCST0_TOUTRD | MMCSD_MMCST0_CRCRD)) {
            return st & MMCSD_MMCST0_TOUTRD ? PBIO_ERROR_TIMEDOUT : PBIO_ERROR_IO;
        }
        // Read whatever the FIFO holds. Polling the FIFO level is robust,
        // unlike the status bits, which are cleared when MMCST0 is read.
        while (!(MMC_REG(MMCSD_MMCST1) & MMCSD_MMCST1_FIFOEMP) && words < PBDRV_SDCARD_BLOCK_SIZE / 4) {
            out[words++] = MMC_REG(MMCSD_MMCDRR);
            start = pbdrv_clock_get_ms();
        }
        if (pbdrv_clock_get_ms() - start > MMC_DATA_TIMEOUT_MS) {
            return PBIO_ERROR_TIMEDOUT;
        }
        if (!pbdrv_sdcard_is_present()) {
            return PBIO_ERROR_NO_DEV;
        }
    }
    return PBIO_SUCCESS;
}

pbio_error_t pbdrv_sdcard_read(uint32_t lba, uint8_t *buf, uint32_t count) {
    if (!pbdrv_sdcard_is_present()) {
        sd.card_ready = false;
        return PBIO_ERROR_NO_DEV;
    }
    if (!sd.card_ready) {
        return PBIO_ERROR_IO;
    }
    for (uint32_t i = 0; i < count; i++) {
        pbio_error_t err = sd_read_block(lba + i, buf + i * PBDRV_SDCARD_BLOCK_SIZE);
        if (err != PBIO_SUCCESS) {
            // Force re-initialization on the next try.
            sd.card_ready = false;
            return err;
        }
    }
    return PBIO_SUCCESS;
}

#endif // PBDRV_CONFIG_SDCARD_EV3
