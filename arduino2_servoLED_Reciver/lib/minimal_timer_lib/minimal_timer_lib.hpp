#pragma once

extern "C" {
#include <stdint.h>
}

#if !defined(__AVR_ATmega328P__) && !defined(__AVR_ATmega328__) && !defined(__AVR_ATmega168__)
#error "minimal_timer_lib only supports ATmega168/328/328P pin mappings."
#endif
static_assert(F_CPU >= static_cast<uint32_t>(1000000) && (F_CPU % static_cast<uint32_t>(1000000) == 0), "Error: F_CPU must be at least 1 MHz and an exact multiple of 1,000,000 Hz.");

//------------------------------------------------------------------------------
// Internal linkage points (NOT part of the public API)
//------------------------------------------------------------------------------
// Compile-time functions have to be available to all source files that use them
// in order to be resolved at compile time, so they live in the header.
// Every register helper stays private to minimal_timer_lib.cpp (anonymous namespace).
namespace timer_detail {
  bool ctcm_init(uint8_t timer_id, uint8_t mode, uint16_t ticks, uint8_t scaler_code, uint8_t channel_code, bool interrupt);
  bool fpwm_init(uint8_t timer_id, uint8_t mode, uint16_t ticks, uint16_t ticks_on, uint8_t scaler_code, bool interrupt);
  bool fpwm_update_ds(uint8_t timer_id, uint8_t duty_cycle);
  bool fpwm_update_us(uint8_t timer_id, uint32_t pulse_us);
  void timer_stop(uint8_t timer_id);

  //------------------------------------------------------------------------------
  // Compile-time helper functions and constants
  //------------------------------------------------------------------------------

  constexpr uint32_t CLOCK_TICKS_PER_MICROSECOND = static_cast<uint32_t>(F_CPU) / static_cast<uint32_t>(1000000);
  constexpr uint32_t MAX_8BIT_PERIOD_US = (static_cast<uint32_t>(256) * static_cast<uint32_t>(1024)) / CLOCK_TICKS_PER_MICROSECOND;
  constexpr uint32_t MAX_16BIT_PERIOD_US = (static_cast<uint32_t>(65536) * static_cast<uint32_t>(1024)) / CLOCK_TICKS_PER_MICROSECOND;

  struct ConfigConst {
    uint16_t ticks;             // Timer ticks per period
    uint8_t scaler_code;         // Register bitmask
    uint16_t rounding_error_us;  // Microseconds lost due to prescaler rounding
  };

  struct PrescalerEntry {
    uint32_t max_ticks;    // Exclusive upper bound
    uint8_t scaler_shift;  // log2(prescaler) for fast division/modulo
    uint8_t scaler_code;
  };

  // Timer 0 (8-bit: max 256 ticks and 5 prescalers)
  constexpr PrescalerEntry TIMER0_LUT[] = {
    { 256,        0,  0b001 }, // prescaler 1
    { 2048,       3,  0b010 }, // prescaler 8
    { 16384,      6,  0b011 }, // prescaler 64
    { 65536,      8,  0b100 }, // prescaler 256
    { UINT32_MAX, 10, 0b101 }  // prescaler 1024
  };

  // Timer 1 (16-bit: max 65536 ticks and 5 prescalers)
  constexpr PrescalerEntry TIMER1_LUT[] = {
    { 65536,      0,  0b001 }, // prescaler 1
    { 524288,     3,  0b010 }, // prescaler 8
    { 4194304,    6,  0b011 }, // prescaler 64
    { 16777216,   8,  0b100 }, // prescaler 256
    { UINT32_MAX, 10, 0b101 }  // prescaler 1024
  };

  // Timer 2 (8-bit: max 256 ticks and 7 prescalers)
  constexpr PrescalerEntry TIMER2_LUT[] = {
    { 256,        0,  0b001 }, // prescaler 1
    { 2048,       3,  0b010 }, // prescaler 8
    { 8192,       5,  0b011 }, // prescaler 32
    { 16384,      6,  0b100 }, // prescaler 64
    { 32768,      7,  0b101 }, // prescaler 128
    { 65536,      8,  0b110 }, // prescaler 256
    { UINT32_MAX, 10, 0b111 }  // prescaler 1024
  };

  constexpr ConfigConst found_prescaler(uint32_t clock_ticks, const PrescalerEntry* lut, uint8_t i) {
    return ConfigConst{
      (clock_ticks >> lut[i].scaler_shift) == 0 ? 0
        : static_cast<uint16_t>((clock_ticks >> lut[i].scaler_shift) - 1),  // timer_ticks = clock_ticks / prescaler
      lut[i].scaler_code,
      static_cast<uint16_t>((clock_ticks & ((static_cast<uint32_t>(1) << lut[i].scaler_shift) - 1)) / CLOCK_TICKS_PER_MICROSECOND)  // rounding error in microseconds
    };
  }

  // Recursive helper compatible with C++11 constexpr rules
  constexpr ConfigConst find_prescaler(uint32_t clock_ticks, const PrescalerEntry* lut, uint8_t i = 0) {
    return clock_ticks < lut[i].max_ticks ? found_prescaler(clock_ticks, lut, i)
      : find_prescaler(clock_ticks, lut, i + 1);
  }

  template <uint8_t timer_id, uint32_t period_us>
  constexpr ConfigConst calculate_config() {
    return find_prescaler(
      period_us * CLOCK_TICKS_PER_MICROSECOND,
      timer_id == 0 ? TIMER0_LUT
        : (timer_id == 1 ? TIMER1_LUT
          : TIMER2_LUT)
    );
  }


  // 1 to 199 = 0.5% to 99.5%
  // Uses 16-bit fixed-point ratio (1/200 ≈ 328/65536) to avoid 32-bit software division.
  // Note: (duty_cycle * 328) is at most 199 * 328 = 65,272 (< 2^16), so multiplying by
  // (top_ticks + 1) <= 65,536 fits cleanly inside uint32_t without overflowing.
  constexpr uint16_t ds_to_ticks_on(uint8_t duty_cycle, uint16_t top_ticks) {
    return (((static_cast<uint32_t>(duty_cycle) * static_cast<uint32_t>(328)) * (static_cast<uint32_t>(top_ticks) + 1)) >> 16);
  }

  constexpr uint16_t us_to_ticks(uint32_t microseconds, uint8_t log2_timer_ticks_per_clock_tick) {
    return ((microseconds * CLOCK_TICKS_PER_MICROSECOND) >> log2_timer_ticks_per_clock_tick);
  }
}

//------------------------------------------------------------------------------
// Public functions
//------------------------------------------------------------------------------

/******************************************************************************
 *   Function: ctcm_init<uint8_t timer_id, uint32_t period_us, bool pin, bool interrupt>()
 *      Description:
 *          Initializes the specified timer in Clear Timer on Compare Match mode
 *      Arguments:
 *          timer_id - Timer ID to use (0, 1, or 2)
 *          period_us - Period in microseconds (us)
 *          pin - Enable the GPIO pin to use for output
 *            Channel B (GPIO_5, GPIO_10, or GPIO_3) is used for timers 0, 1, and 2 respectively
 *            Pin will toggle each period, so effective waveform is 50% duty cycle over two periods
 *          interrupt - Enable interrupt on TOP; happens at the same time as GPIO pin toggle
 *      Returns:
 *          true - the initialization was successful
 *          false - the timer is already initialized
 *            (the only check that must be done at runtime)
 *******************************************************************************/
template <uint8_t timer_id, uint32_t period_us, bool pin, bool interrupt>
inline bool ctcm_init() {
  // Compile-time checks:
  static_assert(timer_id <= 2, "Error: Timer ID must be 0, 1, or 2.");
  static_assert(period_us != 0, "Error: Period must be at least 1 us.");
  static_assert(timer_id == 1 || period_us <= timer_detail::MAX_8BIT_PERIOD_US, "Error: 8-bit Timer (0 or 2) exceeds maximum period.");
  static_assert(timer_id != 1 || period_us <= timer_detail::MAX_16BIT_PERIOD_US, "Error: 16-bit Timer (1) exceeds maximum period.");

  constexpr timer_detail::ConfigConst config = timer_detail::calculate_config<timer_id, period_us>();
  static_assert(config.ticks != 0, "Error: Period rounds to an invalid value.");

  constexpr uint8_t mode = (timer_id == 1) ? 4 : 2;
  constexpr uint8_t channel_code = pin ? 0b0001 : 0b0000;

  return timer_detail::ctcm_init(timer_id, mode, config.ticks, config.scaler_code, channel_code, interrupt);
}

/******************************************************************************
 *   Function: fpwm_init<uint8_t timer_id, uint32_t period_us, bool interrupt, uint8_t duty_cycle>()
 *      Description:
 *          Initializes the specified timer in Fast Pulse Width Modulation mode
 *          Pin is always enabled for PWM output
 *          Channel B (GPIO_5, GPIO_10, or GPIO_3) is used for timers 0, 1, and 2 respectively
 *      Arguments:
 *          timer_id - Timer ID to use (0, 1, or 2)
 *          period_us - Period in microseconds (us)
 *          interrupt - Enable interrupt on TOP
 *            happens at the same time as GPIO pin rising edge, and timer resets to 0
 *          duty_cycle - The duty cycle of the PWM signal
 *            half percent precision (1 to 199 = 0.5% to 99.5%)
 *      Returns:
 *          true - the initialization was successful
 *          false - the timer is already initialized
 *            (the only check that must be done at runtime)
 *******************************************************************************/
template <uint8_t timer_id, uint32_t period_us, bool interrupt, uint8_t duty_cycle>
inline bool fpwm_init() {
  // Compile-time proccessing:
  static_assert(timer_id <= 2, "Error: Timer ID must be 0, 1, or 2.");
  static_assert(period_us != 0, "Error: Period must be at least 1 us.");
  static_assert(timer_id == 1 || period_us <= timer_detail::MAX_8BIT_PERIOD_US, "Error: 8-bit Timer (0 or 2) exceeds maximum period.");
  static_assert(timer_id != 1 || period_us <= timer_detail::MAX_16BIT_PERIOD_US, "Error: 16-bit Timer (1) exceeds maximum period.");
  static_assert(duty_cycle != 0 && duty_cycle <= 199, "Error: Duty cycle must be from 1 to 199.");

  constexpr timer_detail::ConfigConst config = timer_detail::calculate_config<timer_id, period_us>();
  static_assert(config.ticks != 0, "Error: Period rounds to an invalid value.");

  // FPWM starts on then turns off at the compare match
  constexpr uint16_t ticks_on = timer_detail::ds_to_ticks_on(duty_cycle, config.ticks);
  static_assert(ticks_on != 0 && ticks_on < config.ticks, "Error: Duty cycle rounds to an invalid value.");
  constexpr uint8_t mode = (timer_id == 1) ? 15 : 7;

  return timer_detail::fpwm_init(timer_id, mode, config.ticks, ticks_on, config.scaler_code, interrupt);
}

/******************************************************************************
 *   Function: fpwm_update_ds<uint8_t timer_id>(uint8_t duty_cycle)
 *      Description:
 *          Updates the specified timer in Fast Pulse Width Modulation mode
 *          FPWM's compare register is double buffered, so the update will take effect on the next period
 *      Arguments:
 *          timer_id - Timer ID to use (0, 1, or 2)
 *          duty_cycle - The duty cycle of the PWM signal
 *            half percent precision (1 to 199 = 0.5% to 99.5%)
 *      Returns:
 *          true - the update was successful
 *          false - the timer is not initialized for PWM or the duty cycle is invalid
 *******************************************************************************/
template <uint8_t timer_id>
inline bool fpwm_update_ds(uint8_t duty_cycle) {
  static_assert(timer_id <= 2, "Error: Timer ID must be 0, 1, or 2.");

  return timer_detail::fpwm_update_ds(timer_id, duty_cycle);
}

/******************************************************************************
 *   Function: fpwm_update_us<uint8_t timer_id>(uint32_t pulse_us)
 *      Description:
 *          Updates the specified timer in Fast Pulse Width Modulation mode
 *          FPWM's compare register is double buffered,
 *          so the update will take effect on the next period
 *      Arguments:
 *          timer_id - Timer ID to use (0, 1, or 2)
 *          pulse_us - The pulse width of the PWM signal in microseconds (us)
 *            This is the length of time the output pin is high during each period
 *      Returns:
 *          true - the update was successful
 *          false - the timer is not initialized for PWM or the microsecond value is invalid
 *******************************************************************************/
template <uint8_t timer_id>
inline bool fpwm_update_us(uint32_t pulse_us) {
  static_assert(timer_id <= 2, "Error: Timer ID must be 0, 1, or 2.");

  return timer_detail::fpwm_update_us(timer_id, pulse_us);
}

/******************************************************************************
 *   Function: timer_stop<uint8_t timer_id>()
 *      Description:
 *          Stops the specified timer
 *      Arguments:
 *          timer_id - Timer ID to use (0, 1, or 2)
 *******************************************************************************/
template <uint8_t timer_id>
inline void timer_stop() {
  static_assert(timer_id <= 2, "Error: Timer ID must be 0, 1, or 2.");

  return timer_detail::timer_stop(timer_id);
}