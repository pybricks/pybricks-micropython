// SPDX-License-Identifier: MIT
// Copyright (c) 2025 The Pybricks Authors

#include <pbdrv/config.h>

#if PBDRV_CONFIG_SOUND_EV3

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include <pbdrv/gpio.h>
#include <pbdrv/sound.h>
#include <pbio/error.h>

#include <tiam1808/armv5/am1808/interrupt.h>

#include <tiam1808/ehrpwm.h>
#include <tiam1808/hw/soc_AM1808.h>
#include <tiam1808/hw/hw_syscfg0_AM1808.h>
#include <tiam1808/hw/hw_types.h>
#include <tiam1808/psc.h>

#include "../drv/gpio/gpio_ev3.h"

// This module covers the frequency range from 64 Hz to 10 kHz.
// It uses a maximum duty cycle of 1/16, and it controls volume
// by shortening the duty cycle. The hardware has a resolution
// of 16 bits for the period counter, and we want 8 bits for the volume,
// so we use the following timebase division factors to make this work:
//
// 64 Hz - 900 Hz   => /40
// 900 Hz - 8 kHz   => /4
// 8 kHz - 10 kHz   => /1

// Audio amplifier enable
static const pbdrv_gpio_t pin_sound_en = PBDRV_GPIO_EV3_PIN(13, 3, 0, 6, 15);
// Audio output pin
#define SYSCFG_PINMUX3_PINMUX3_7_4_GPIO0_0 0
static const pbdrv_gpio_t pin_audio = PBDRV_GPIO_EV3_PIN(3, 7, 4, 0, 0);

// Sampled sound ("stream")
//
// The same PWM output is run at a fixed frequency above what people can hear,
// and the duty cycle follows the samples. An interrupt on every second PWM
// period sets the next duty cycle. Silence is a duty cycle of one half, so
// the output is moved there gently before the sound and back to zero after
// it, to avoid clicks.

// PWM frequency while streaming. With the timebase running at the module
// clock, this leaves more than 12 bits of resolution for the duty cycle.
#define STREAM_PWM_HZ 32000
#define STREAM_PWM_PERIOD (SOC_EHRPWM_0_MODULE_FREQ / STREAM_PWM_HZ)
#define STREAM_PWM_CENTER (STREAM_PWM_PERIOD / 2)
// Number of PWM periods per interrupt, and the resulting update rate.
#define STREAM_PERIODS_PER_UPDATE 2
#define STREAM_UPDATE_HZ (STREAM_PWM_HZ / STREAM_PERIODS_PER_UPDATE)
// The loudest sample moves the duty cycle this far from the center.
#define STREAM_PWM_SWING (STREAM_PWM_CENTER * 9 / 10)
// Change of the duty cycle per update when moving to and from the center.
// This takes about 30 ms.
#define STREAM_RAMP_STEP 5
// Number of samples that can wait to be played. Must be a power of 2.
#define STREAM_BUFFER_SIZE 4096
// One sample step in the fixed point format of the read position.
#define STREAM_ONE (1 << 16)

typedef enum {
    /** Not streaming. */
    STREAM_STATE_OFF,
    /** Moving the output to the center. */
    STREAM_STATE_RAMP_UP,
    /** Playing samples. */
    STREAM_STATE_PLAYING,
    /** Moving the output back to zero. */
    STREAM_STATE_RAMP_DOWN,
} stream_state_t;

static struct {
    volatile stream_state_t state;
    /** Set when no more samples will come. */
    volatile bool finishing;
    /** Samples go in at head (thread) and come out at tail (interrupt). */
    int16_t buffer[STREAM_BUFFER_SIZE];
    volatile uint32_t head;
    volatile uint32_t tail;
    /** The two samples around the current position, and the position between them. */
    int32_t previous;
    int32_t next;
    uint32_t phase;
    /** How far the position moves per update. */
    uint32_t step;
    /** Duty cycle swing for the loudest sample, at the chosen volume. */
    int32_t swing;
    /** Duty cycle without sound, while ramping. */
    uint32_t level;
} stream;

/** Turns streaming off at the hardware level. */
static void stream_disable(void) {
    EHRPWMETIntDisable(SOC_EHRPWM_0_REGS);
    stream.state = STREAM_STATE_OFF;
}

static void stream_shut_output(void) {
    // Force the output low
    EHRPWMAQContSWForceOnB(SOC_EHRPWM_0_REGS, EHRPWM_AQCSFRC_CSFB_LOW, EHRPWM_AQSFRC_RLDCSF_IMMEDIATE);
    // Clean up counter
    HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) |= EHRPWM_TBCTL_CTRMODE_STOPFREEZE;
    EHRPWMWriteTBCount(SOC_EHRPWM_0_REGS, 0);
}

static void stream_isr(void) {
    IntSystemStatusClear(SYS_INT_EHRPWM0);
    EHRPWMETIntClear(SOC_EHRPWM_0_REGS);

    uint32_t duty = 0;

    switch (stream.state) {
        case STREAM_STATE_RAMP_UP:
            stream.level += STREAM_RAMP_STEP;
            if (stream.level >= STREAM_PWM_CENTER) {
                stream.level = STREAM_PWM_CENTER;
                stream.state = STREAM_STATE_PLAYING;
            }
            duty = stream.level;
            break;

        case STREAM_STATE_PLAYING: {
            stream.phase += stream.step;
            while (stream.phase >= STREAM_ONE) {
                stream.phase -= STREAM_ONE;
                stream.previous = stream.next;
                uint32_t tail = stream.tail;
                if (tail != stream.head) {
                    stream.next = stream.buffer[tail];
                    stream.tail = (tail + 1) & (STREAM_BUFFER_SIZE - 1);
                } else if (stream.finishing) {
                    // Played everything. End on silence.
                    stream.next = 0;
                    if (stream.previous == 0) {
                        stream.state = STREAM_STATE_RAMP_DOWN;
                    }
                }
                // Otherwise the samples came too late: hold the last one.
            }
            // Straight line between the two samples around the position.
            int32_t sample = stream.previous +
                (((stream.next - stream.previous) * (int32_t)(stream.phase >> 1)) >> 15);
            duty = STREAM_PWM_CENTER + ((sample * stream.swing) >> 15);
            break;
        }

        case STREAM_STATE_RAMP_DOWN:
            if (stream.level > STREAM_RAMP_STEP) {
                stream.level -= STREAM_RAMP_STEP;
                duty = stream.level;
            } else {
                stream_disable();
                stream_shut_output();
            }
            break;

        default:
            stream_disable();
            break;
    }

    // This goes to the shadow register and is used from the next period on.
    HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_CMPB) = duty;
}

pbio_error_t pbdrv_sound_stream_start(uint32_t sample_rate, uint16_t sample_attenuator) {
    // Each update can step over at most one sample, or sound would be lost.
    if (sample_rate == 0 || sample_rate > STREAM_UPDATE_HZ) {
        return PBIO_ERROR_INVALID_ARG;
    }

    pbdrv_sound_stop();

    if (sample_attenuator > INT16_MAX) {
        sample_attenuator = INT16_MAX;
    }

    stream.finishing = false;
    stream.head = 0;
    stream.tail = 0;
    stream.previous = 0;
    stream.next = 0;
    stream.phase = 0;
    // No overflow: the rate is at most STREAM_UPDATE_HZ, which is below 65536.
    stream.step = sample_rate * STREAM_ONE / STREAM_UPDATE_HZ;
    stream.swing = STREAM_PWM_SWING * sample_attenuator / INT16_MAX;
    stream.level = 0;

    // Turn speaker amplifier on (and leave it on, see pbdrv_beep_start).
    pbdrv_gpio_out_high(&pin_sound_en);

    // Timebase at the module clock.
    HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) = (HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) &
        ~(EHRPWM_TBCTL_CLKDIV | EHRPWM_TBCTL_HSPCLKDIV)) |
        (EHRPWM_TBCTL_CLKDIV_DIVBY1 << EHRPWM_TBCTL_CLKDIV_SHIFT) |
        (EHRPWM_TBCTL_HSPCLKDIV_DIVBY1 << EHRPWM_TBCTL_HSPCLKDIV_SHIFT);

    // Start at a duty cycle of zero. New values are taken over when the
    // counter is at zero, so that a period is never cut in two.
    EHRPWMLoadCMPB(SOC_EHRPWM_0_REGS, 0, false, EHRPWM_CMPCTL_LOADBMODE_TBCTRZERO, true);
    EHRPWMPWMOpPeriodSet(SOC_EHRPWM_0_REGS, STREAM_PWM_PERIOD, EHRPWM_COUNT_UP, true);

    // Interrupt at the start of every second period.
    EHRPWMETIntSourceSelect(SOC_EHRPWM_0_REGS, EHRPWM_ETSEL_INTSEL_TBCTREQUZERO);
    EHRPWMETIntPrescale(SOC_EHRPWM_0_REGS, STREAM_PERIODS_PER_UPDATE);
    EHRPWMETIntClear(SOC_EHRPWM_0_REGS);

    stream.state = STREAM_STATE_RAMP_UP;
    EHRPWMETIntEnable(SOC_EHRPWM_0_REGS);

    // Stop forcing output low
    EHRPWMAQContSWForceOnB(SOC_EHRPWM_0_REGS, 0, EHRPWM_AQSFRC_RLDCSF_IMMEDIATE);

    return PBIO_SUCCESS;
}

uint32_t pbdrv_sound_stream_write(const int16_t *samples, uint32_t count) {
    if (stream.state == STREAM_STATE_OFF || stream.finishing) {
        return 0;
    }
    uint32_t written = 0;
    uint32_t head = stream.head;
    while (written < count) {
        uint32_t next = (head + 1) & (STREAM_BUFFER_SIZE - 1);
        if (next == stream.tail) {
            break;
        }
        stream.buffer[head] = samples[written++];
        head = next;
    }
    stream.head = head;
    return written;
}

void pbdrv_sound_stream_finish(void) {
    stream.finishing = true;
}

bool pbdrv_sound_stream_is_active(void) {
    return stream.state != STREAM_STATE_OFF;
}

void pbdrv_sound_stop() {
    // End sampled sound
    stream_disable();
    // Force the output low
    EHRPWMAQContSWForceOnB(SOC_EHRPWM_0_REGS, EHRPWM_AQCSFRC_CSFB_LOW, EHRPWM_AQSFRC_RLDCSF_IMMEDIATE);
    // Clean up counter
    HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) |= EHRPWM_TBCTL_CTRMODE_STOPFREEZE;
    EHRPWMWriteTBCount(SOC_EHRPWM_0_REGS, 0);
}

void pbdrv_beep_start(uint32_t frequency, uint16_t sample_attenuator) {
    // A beep replaces sampled sound
    stream_disable();

    // A frequency of 0 is equivalent to turning the sound off
    if (frequency == 0) {
        pbdrv_sound_stop();
        return;
    }

    // Turn speaker amplifier on
    // We turn the amplifier on and leave it turned on, because otherwise
    // it will generate a popping sound each time it is enabled.
    pbdrv_gpio_out_high(&pin_sound_en);

    // Clamp the frequency into the supported range
    if (frequency < 64) {
        frequency = 64;
    }
    if (frequency > 10000) {
        frequency = 10000;
    }

    // Clamp the volume into the supported range
    if (sample_attenuator > INT16_MAX) {
        sample_attenuator = INT16_MAX;
    }
    // Extract bits[14:7] for our 8-bit volume resolution
    sample_attenuator >>= 7;

    // Configure the timebase depending on which bucket the frequency is in.
    // Don't use EHRPWMTimebaseClkConfig because its calculation algorithm
    // isn't very good and is also tricky to fix.
    uint32_t timebase_div;
    if (frequency < 900) {
        timebase_div = 40;
        HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) = (HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) &
            ~(EHRPWM_TBCTL_CLKDIV | EHRPWM_TBCTL_HSPCLKDIV)) |
            (EHRPWM_TBCTL_CLKDIV_DIVBY4 << EHRPWM_TBCTL_CLKDIV_SHIFT) |
            (EHRPWM_TBCTL_HSPCLKDIV_DIVBY10 << EHRPWM_TBCTL_HSPCLKDIV_SHIFT);
    } else if (frequency < 8000) {
        timebase_div = 4;
        HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) = (HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) &
            ~(EHRPWM_TBCTL_CLKDIV | EHRPWM_TBCTL_HSPCLKDIV)) |
            (EHRPWM_TBCTL_CLKDIV_DIVBY4 << EHRPWM_TBCTL_CLKDIV_SHIFT) |
            (EHRPWM_TBCTL_HSPCLKDIV_DIVBY1 << EHRPWM_TBCTL_HSPCLKDIV_SHIFT);
    } else {
        timebase_div = 1;
        HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) = (HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) &
            ~(EHRPWM_TBCTL_CLKDIV | EHRPWM_TBCTL_HSPCLKDIV)) |
            (EHRPWM_TBCTL_CLKDIV_DIVBY1 << EHRPWM_TBCTL_CLKDIV_SHIFT) |
            (EHRPWM_TBCTL_HSPCLKDIV_DIVBY1 << EHRPWM_TBCTL_HSPCLKDIV_SHIFT);
    }

    // The way that this code controls volume by adjusting the duty cycle
    // is not linear across the frequency range. For a basic beep driver,
    // this empirical formula compensates well enough.
    uint32_t freq_adj = powf(2, log10f(frequency) - 3) * 256;

    uint32_t pwm_period = (SOC_EHRPWM_0_MODULE_FREQ / timebase_div + frequency / 2) / frequency;
    uint32_t pwm_duty_cycle = (pwm_period * sample_attenuator / 256) / 16 * freq_adj / 256;

    // Program PWM to generate a square wave of this frequency + duty cycle
    EHRPWMLoadCMPB(SOC_EHRPWM_0_REGS, pwm_duty_cycle, true, 0, true);
    EHRPWMPWMOpPeriodSet(SOC_EHRPWM_0_REGS, pwm_period, EHRPWM_COUNT_UP, true);

    // Stop forcing output low
    EHRPWMAQContSWForceOnB(SOC_EHRPWM_0_REGS, 0, EHRPWM_AQSFRC_RLDCSF_IMMEDIATE);
}

void pbdrv_sound_init() {
    // Turn on EPWM
    PSCModuleControl(SOC_PSC_1_REGS, HW_PSC_EHRPWM, PSC_POWERDOMAIN_ALWAYS_ON, PSC_MDCTL_NEXT_ENABLE);

    // The stop function performs various initializations
    pbdrv_sound_stop();

    // Program EPWM to generate the desired wave shape
    // Pulse goes high @ t=0
    // Pulse goes low  @ t=CMPB
    EHRPWMConfigureAQActionOnB(
        SOC_EHRPWM_0_REGS,
        EHRPWM_AQCTLB_ZRO_EPWMXBHIGH,
        EHRPWM_AQCTLB_PRD_DONOTHING,
        EHRPWM_AQCTLB_CAU_DONOTHING,
        EHRPWM_AQCTLB_CAD_DONOTHING,
        EHRPWM_AQCTLB_CBU_EPWMXBLOW,
        EHRPWM_AQCTLB_CBD_DONOTHING,
        EHRPWM_AQSFRC_ACTSFB_DONOTHING
        );
    // Disable unused features
    EHRPWMDBOutput(SOC_EHRPWM_0_REGS, EHRPWM_DBCTL_OUT_MODE_BYPASS);
    EHRPWMChopperDisable(SOC_EHRPWM_0_REGS);
    EHRPWMTZTripEventDisable(SOC_EHRPWM_0_REGS, false);
    EHRPWMTZTripEventDisable(SOC_EHRPWM_0_REGS, true);

    // Interrupt for sampled sound, enabled only while streaming
    EHRPWMETIntDisable(SOC_EHRPWM_0_REGS);
    IntRegister(SYS_INT_EHRPWM0, stream_isr);
    IntChannelSet(SYS_INT_EHRPWM0, 2);
    IntSystemEnable(SYS_INT_EHRPWM0);

    // Configure IO pin mode
    pbdrv_gpio_alt(&pin_audio, SYSCFG_PINMUX3_PINMUX3_7_4_EPWM0B);
}

#endif // PBDRV_CONFIG_SOUND_EV3
