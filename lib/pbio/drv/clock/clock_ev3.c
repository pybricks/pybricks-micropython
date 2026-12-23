// SPDX-License-Identifier: MPL-1.0 AND MIT
// Copyright (c) 2016 Tobias Schießl
// Copyright (c) 2024 The Pybricks Authors

#include <pbdrv/config.h>

#if PBDRV_CONFIG_CLOCK_TIAM1808

#include <stdbool.h>
#include <stdint.h>

#include <pbdrv/clock.h>

#include <pbio/os.h>

#include "pbio_os_config.h"

#include <tiam1808/armv5/am1808/interrupt.h>
#include <tiam1808/armv5/cpu.h>
#include <tiam1808/hw/hw_syscfg0_AM1808.h>
#include <tiam1808/hw/soc_AM1808.h>
#include <tiam1808/timer.h>

// The input to the Timer0 module is PLL0_AUXCLK. This will always run at 24 MHz on the EV3,
// regardless of what the CPU speed is set to. We configure the timer to generate interrupts
// every millisecond, and we configure the timer to reset to 0 when it reaches a count value
// corresponding to one millisecond of time. Finer timing resolution can be obtained by
// combining the software-managed millisecond counter with the timer value.
//
// The system tick uses the "12" half of the timer, and the PRU1 (TODO) uses the "34" half.
static const uint32_t auxclk_freq_hz = SOC_ASYNC_2_FREQ;
static const uint32_t timer_ms_period = (auxclk_freq_hz / 1000) - 1;

/**
 * The current tick in milliseconds
 */
volatile uint32_t pbdrv_clock_ticks;

/**
 * The systick interrupt service routine (ISR) which will be called every millisecond.
 */
void systick_isr_C(void) {
    /* Clear the interrupt status in AINTC and in timer */
    IntSystemStatusClear(SYS_INT_TINT12_0);
    TimerIntStatusClear(SOC_TMR_0_REGS, TMR_INTSTAT12_TIMER_NON_CAPT);

    pbdrv_clock_ticks++;

    pbio_os_request_poll();
}

/**
 * Initialize the systick module, i.e. the hardware timer of the SoC
 *
 * This function will register the corresponding ISR, enable the timer
 * interrupt and configure interrupt channel 2 (normal interrupt) for the
 * hardware timer.
 */
void pbdrv_clock_init(void) {
    /* Set up the ARM Interrupt Controller for generating timer interrupt */

    /* Set up the timer */
    TimerConfigure(SOC_TMR_0_REGS, TMR_CFG_32BIT_UNCH_CLK_BOTH_INT);
    TimerPeriodSet(SOC_TMR_0_REGS, TMR_TIMER12, timer_ms_period);

    /* Register the Timer ISR */
    IntRegister(SYS_INT_TINT12_0, systick_isr_C);

    /* Set the channel number for Timer interrupt, it will map to IRQ */
    IntChannelSet(SYS_INT_TINT12_0, 3);

    /* Enable timer interrupts in AINTC */
    IntSystemEnable(SYS_INT_TINT12_0);

    /* Enable the timer interrupt */
    TimerIntEnable(SOC_TMR_0_REGS, TMR_INT_TMR12_NON_CAPT_MODE);

    /* Start the timer */
    TimerEnable(SOC_TMR_0_REGS, TMR_TIMER12, TMR_ENABLE_CONT);
}

/**
 * Gets the current clock time in the given units.
 *
 * The timer starts over by itself, but the ticks are only updated when the
 * interrupt is handled. Without considering this, time can go backwards.
 *
 * @param [in]  units_per_ms    The number of units per millisecond, such as
 *                              1000 to get microseconds.
 * @return                      The time in these units. Wraps around at 32 bits.
 */
static uint32_t pbdrv_clock_get_time(uint32_t units_per_ms) {
    pbio_os_irq_flags_t flags = pbio_os_hook_disable_irq();
    uint32_t count = TimerCounterGet(SOC_TMR_0_REGS, TMR_TIMER12);
    uint32_t ticks = pbdrv_clock_ticks;
    bool pending = TimerIntStatusGet(SOC_TMR_0_REGS, TMR_INTSTAT12_TIMER_NON_CAPT);
    pbio_os_hook_enable_irq(flags);

    // If the timer started over just after reading the count, the count is still
    // from before that, so the tick must not be added yet. The reads above take
    // much less than the 50 us allowed for this.
    if (pending && count < timer_ms_period - timer_ms_period / 20) {
        ticks++;
    }
    return ticks * units_per_ms + count * units_per_ms / (timer_ms_period + 1);
}

uint32_t pbdrv_clock_get_us(void) {
    return pbdrv_clock_get_time(1000);
}

uint32_t pbdrv_clock_get_ms(void) {
    return pbdrv_clock_ticks;
}

uint32_t pbdrv_clock_get_100us(void) {
    return pbdrv_clock_get_time(10);
}

#endif // PBDRV_CONFIG_CLOCK_TIAM1808
