#pragma once

extern "C" {
#include <stdint.h>
}

//------------------------------------------------------------------------------
// Internal linkage points (NOT part of the public API)
//------------------------------------------------------------------------------
// Templates must be fully visible to every translation unit that instantiates
// them, so they live in this header. These two functions are the ONLY symbols
// the templates need from the .cpp file. Every register helper, lookup table,
// and struct stays private to minimal_timer_lib.cpp (anonymous namespace).
namespace timer_detail {
  void ctcm_apply(uint8_t timer_id, uint32_t period_us, bool pin, bool interrupt);
  void fpwm_apply(uint8_t timer_id, uint32_t period_us, bool pin, bool interrupt, uint8_t duty_cycle);
  bool fpwm_update_ds(uint8_t timer_id, uint8_t duty_cycle);
  bool fpwm_update_us(uint8_t timer_id, uint32_t pulse_us);
}

//------------------------------------------------------------------------------
// Public functions
//------------------------------------------------------------------------------

/******************************************************************************
 *   Function: ctcm_init<uint8_t timer_id, uint32_t period_us, bool pin, bool interrupt>()
 *      Arguments:
 *          timer_id - Timer ID to use (0, 1, or 2)
 *          period_us - Period in microseconds (us)
 *          pin - Enable the GPIO pin to use for output
 *            channel B (GPIO_3, GPIO_5, or GPIO_10) is used for timers 0, 2, and 1 respectively
 *            pin will toggle each period, so effective waveform is 50% duty cycle over two periods
 *          interrupt - Enable interrupt on compare match; happens at the same time as GPIO pin toggle (twice per period)
 *******************************************************************************/
template <uint8_t timer_id, uint32_t period_us, bool pin, bool interrupt>
inline void ctcm_init() {
  // Compile-time checks:
  static_assert(timer_id <= 2, "Error: Timer ID must be 0, 1, or 2.");
  static_assert(!(timer_id != 1 && period_us > 16384), "Error: 8-bit Timers (0 and 2) cannot exceed 16,384 us.");
  static_assert(period_us >= 1, "Error: Period must be at least 1 us.");
  static_assert(period_us < 4194304, "Error: 16-bit Timer (1) cannot exceed 4,194,304 us.");

  timer_detail::ctcm_apply(timer_id, period_us, pin, interrupt);
}

/******************************************************************************
 *   Function: fpwm_init<uint8_t timer_id, uint32_t period_us, bool pin, bool interrupt, uint8_t duty_cycle>()
 *      Arguments:
 *          timer_id - Timer ID to use (0, 1, or 2)
 *          period_us - Period in microseconds (us)
 *          pin - Enable the GPIO pin to use for output
 *            channel B (GPIO_3, GPIO_5, or GPIO_10) is used for timers 0, 2, and 1 respectively
 *            pin will toggle each period, so effective waveform is 50% duty cycle over two periods
 *          interrupt - Enable interrupt on TOP; happens at the same time as timer resets to 0 (once per period)
 *          duty_cycle - The duty cycle of the PWM signal, half percent precision (0-200 = 0%-100%)
 *******************************************************************************/
template <uint8_t timer_id, uint32_t period_us, bool pin, bool interrupt, uint8_t duty_cycle>
inline void fpwm_init() {
  // Compile-time checks:
  static_assert(timer_id <= 2, "Error: Timer ID must be 0, 1, or 2.");
  static_assert(!(timer_id != 1 && period_us > 16384), "Error: 8-bit Timers (0 and 2) cannot exceed 16,384 us.");
  static_assert(period_us < 4194304, "Error: 16-bit Timer (1) cannot exceed 4,194,304 us.");
  static_assert(period_us >= 1, "Error: Period must be at least 1 us.");
  static_assert(duty_cycle <= 200, "Error: Duty cycle must be between 0 and 200.");

  timer_detail::fpwm_apply(timer_id, period_us, pin, interrupt, duty_cycle);
}

// Updates return false if the timer is not initialized for PWM or the value is invalid.
//                true  if the update was successful.
// Runtime updates validate their value before checking the configured timer.
template <uint8_t timer_id>
inline bool fpwm_update_ds(uint8_t duty_cycle) {
  static_assert(timer_id <= 2, "Error: Timer ID must be 0, 1, or 2.");

  return timer_detail::fpwm_update_ds(timer_id, duty_cycle);
}

template <uint8_t timer_id>
inline bool fpwm_update_us(uint32_t pulse_us) {
  static_assert(timer_id <= 2, "Error: Timer ID must be 0, 1, or 2.");

  return timer_detail::fpwm_update_us(timer_id, pulse_us);
}

bool ctcm_stop(uint8_t timer_id);