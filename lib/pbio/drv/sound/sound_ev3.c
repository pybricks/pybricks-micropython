// SPDX-License-Identifier: MIT
// Copyright (c) 2025 The Pybricks Authors

#include <pbdrv/config.h>

#if PBDRV_CONFIG_SOUND_EV3

#include <math.h>
#include <stdint.h>

#include <pbdrv/gpio.h>
#include <pbdrv/sound.h>

#include <tiam1808/ehrpwm.h>
#include <tiam1808/hw/soc_AM1808.h>
#include <tiam1808/hw/hw_syscfg0_AM1808.h>
#include <tiam1808/hw/hw_types.h>
#include <tiam1808/psc.h>
#include <tiam1808/armv5/am1808/interrupt.h>
#include <tiam1808/hw/hw_ehrpwm.h>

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

#if PBDRV_CONFIG_SOUND_PCM
static void pbdrv_sound_pcm_halt(void);
#endif

void pbdrv_sound_stop() {
    #if PBDRV_CONFIG_SOUND_PCM
    pbdrv_sound_pcm_halt();
    #endif
    // Force the output low
    EHRPWMAQContSWForceOnB(SOC_EHRPWM_0_REGS, EHRPWM_AQCSFRC_CSFB_LOW, EHRPWM_AQSFRC_RLDCSF_IMMEDIATE);
    // Clean up counter
    HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) |= EHRPWM_TBCTL_CTRMODE_STOPFREEZE;
    EHRPWMWriteTBCount(SOC_EHRPWM_0_REGS, 0);
}

#if PBDRV_CONFIG_SOUND_PCM

// PCM playback works as a PWM DAC: EHRPWM0B runs at an ultrasonic carrier
// that is an integer multiple of the sample rate. The event trigger raises an
// interrupt every PCM_CARRIER_MULTIPLE periods, and the interrupt loads the
// next sample as the duty cycle. CMPB is shadowed and loaded at counter
// zero, so a new value always applies to a whole period.
//
// Silence is 50% duty, but the output rests at 0% when idle. To avoid a
// click, playback ramps from 0% to 50% before the first sample and back to
// 0% after the last one.

#define PCM_BUF_SAMPLES (256)
#define PCM_RAMP_STEPS (256)

typedef enum {
    PCM_PHASE_RAMP_IN,
    PCM_PHASE_PLAY,
    PCM_PHASE_RAMP_OUT,
} pcm_phase_t;

static struct {
    pbdrv_sound_pcm_refill_t refill;
    void *context;
    int16_t buf[2][PCM_BUF_SAMPLES];
    volatile uint32_t len[2];
    volatile uint8_t current;
    volatile uint32_t pos;
    volatile bool playing;
    pcm_phase_t phase;
    uint32_t ramp_step;
    int32_t last_duty;
    int32_t ramp_from;
    uint32_t half_period;
    int32_t gain; // Q15 gain applied to samples, includes volume.
} pcm;

static void pbdrv_sound_pcm_halt(void) {
    EHRPWMETIntDisable(SOC_EHRPWM_0_REGS);
    EHRPWMETIntClear(SOC_EHRPWM_0_REGS);
    pcm.playing = false;
}

static void pbdrv_sound_pcm_isr(void) {
    IntSystemStatusClear(SYS_INT_EHRPWM0);
    EHRPWMETIntClear(SOC_EHRPWM_0_REGS);

    if (!pcm.playing) {
        return;
    }

    int32_t duty;

    if (pcm.phase == PCM_PHASE_RAMP_IN) {
        duty = 1 + (int32_t)(pcm.half_period - 1) * pcm.ramp_step / PCM_RAMP_STEPS;
        if (++pcm.ramp_step > PCM_RAMP_STEPS) {
            pcm.phase = PCM_PHASE_PLAY;
        }
    } else if (pcm.phase == PCM_PHASE_RAMP_OUT) {
        duty = 1 + (pcm.ramp_from - 1) * (int32_t)(PCM_RAMP_STEPS - pcm.ramp_step) / PCM_RAMP_STEPS;
        if (++pcm.ramp_step > PCM_RAMP_STEPS) {
            // Ramp done: end playback.
            pbdrv_sound_pcm_halt();
            pbdrv_sound_stop();
            return;
        }
    } else {
        if (pcm.pos >= pcm.len[pcm.current]) {
            // This buffer is done. Refill it for later and switch to the other.
            uint8_t done = pcm.current;
            pcm.current ^= 1;
            pcm.pos = 0;
            if (pcm.len[done]) {
                pcm.len[done] = pcm.refill(pcm.context, pcm.buf[done], PCM_BUF_SAMPLES);
            }
            if (pcm.len[pcm.current] == 0) {
                // No more data: ramp down from the last level.
                pcm.phase = PCM_PHASE_RAMP_OUT;
                pcm.ramp_step = 0;
                pcm.ramp_from = pcm.last_duty;
                return;
            }
        }
        int32_t sample = pcm.buf[pcm.current][pcm.pos++];
        duty = (int32_t)pcm.half_period + ((sample * pcm.gain) >> 15);
    }

    if (duty < 1) {
        duty = 1;
    } else if (duty > (int32_t)(2 * pcm.half_period - 1)) {
        duty = 2 * pcm.half_period - 1;
    }
    pcm.last_duty = duty;
    HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_CMPB) = duty;
}

pbio_error_t pbdrv_sound_pcm_start(uint32_t sample_rate, uint16_t sample_attenuator,
    pbdrv_sound_pcm_refill_t refill, void *context) {

    if (sample_rate < 8000 || sample_rate > 22050) {
        return PBIO_ERROR_INVALID_ARG;
    }

    // Stop anything that is playing.
    pbdrv_sound_pcm_halt();
    pbdrv_sound_stop();

    // Prefill both buffers outside of interrupt context.
    pcm.refill = refill;
    pcm.context = context;
    pcm.len[0] = refill(context, pcm.buf[0], PCM_BUF_SAMPLES);
    pcm.len[1] = pcm.len[0] ? refill(context, pcm.buf[1], PCM_BUF_SAMPLES) : 0;
    pcm.current = 0;
    pcm.pos = 0;
    pcm.phase = PCM_PHASE_RAMP_IN;
    pcm.ramp_step = 0;
    pcm.last_duty = 1;
    if (pcm.len[0] == 0) {
        return PBIO_SUCCESS;
    }

    // Carrier above the audible range: 2x or 3x the sample rate.
    uint32_t multiple = sample_rate >= 16000 ? 2 : 3;
    uint32_t period = SOC_EHRPWM_0_MODULE_FREQ / (sample_rate * multiple);
    pcm.half_period = period / 2;

    // Volume: same 15-bit attenuator scale as beeps.
    if (sample_attenuator > INT16_MAX) {
        sample_attenuator = INT16_MAX;
    }
    pcm.gain = (int32_t)pcm.half_period * sample_attenuator / INT16_MAX;

    pbdrv_gpio_out_high(&pin_sound_en);

    // Timebase without division.
    HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) = (HWREGH(SOC_EHRPWM_0_REGS + EHRPWM_TBCTL) &
        ~(EHRPWM_TBCTL_CLKDIV | EHRPWM_TBCTL_HSPCLKDIV)) |
        (EHRPWM_TBCTL_CLKDIV_DIVBY1 << EHRPWM_TBCTL_CLKDIV_SHIFT) |
        (EHRPWM_TBCTL_HSPCLKDIV_DIVBY1 << EHRPWM_TBCTL_HSPCLKDIV_SHIFT);
    // Load the starting duty right away, then switch CMPB to shadow mode
    // so interrupt writes take effect at the next counter zero. Note that
    // enableShadowWrite=true actually selects immediate mode in hardware.
    EHRPWMLoadCMPB(SOC_EHRPWM_0_REGS, 1, true, EHRPWM_CMPCTL_LOADBMODE_TBCTRZERO, true);
    EHRPWMLoadCMPB(SOC_EHRPWM_0_REGS, 1, false, EHRPWM_CMPCTL_LOADBMODE_TBCTRZERO, true);
    EHRPWMPWMOpPeriodSet(SOC_EHRPWM_0_REGS, period, EHRPWM_COUNT_UP, true);

    // Interrupt every `multiple` periods, at counter zero.
    EHRPWMETIntSourceSelect(SOC_EHRPWM_0_REGS, EHRPWM_ETSEL_INTSEL_TBCTREQUZERO);
    EHRPWMETIntPrescale(SOC_EHRPWM_0_REGS, multiple);
    EHRPWMETIntClear(SOC_EHRPWM_0_REGS);
    pcm.playing = true;
    EHRPWMETIntEnable(SOC_EHRPWM_0_REGS);

    // Stop forcing output low.
    EHRPWMAQContSWForceOnB(SOC_EHRPWM_0_REGS, 0, EHRPWM_AQSFRC_RLDCSF_IMMEDIATE);

    return PBIO_SUCCESS;
}

bool pbdrv_sound_pcm_is_playing(void) {
    return pcm.playing;
}

#endif // PBDRV_CONFIG_SOUND_PCM

void pbdrv_beep_start(uint32_t frequency, uint16_t sample_attenuator) {
    #if PBDRV_CONFIG_SOUND_PCM
    pbdrv_sound_pcm_halt();
    #endif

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

    // Configure IO pin mode
    pbdrv_gpio_alt(&pin_audio, SYSCFG_PINMUX3_PINMUX3_7_4_EPWM0B);

    #if PBDRV_CONFIG_SOUND_PCM
    EHRPWMETIntDisable(SOC_EHRPWM_0_REGS);
    IntRegister(SYS_INT_EHRPWM0, pbdrv_sound_pcm_isr);
    IntChannelSet(SYS_INT_EHRPWM0, 2);
    IntSystemEnable(SYS_INT_EHRPWM0);
    #endif
}

#endif // PBDRV_CONFIG_SOUND_EV3
