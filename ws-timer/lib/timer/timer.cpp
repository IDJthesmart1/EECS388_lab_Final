/************************************************************************/
/*                                                                      */
/* NAME:    timer.cpp                                                   */
/* AUTHOR:  William Sierra                                              */
/* DESC:    High-level helper methods and timer control                 */
/*                                                                      */
/************************************************************************/

#include <timer.h>
#include <avr/interrupt.h>
#include <Arduino.h>

/************************************************************************/
/* GLOBAL TIMER CONTROL                                                 */
/************************************************************************/

void enable_interrupt() {
  sei(); // set SREG I-bit
}

void disable_interrupt() {
  cli(); // clear SREG I-bit
}

/************************************************************************/
/* TIMER CONTROLS                                                       */
/************************************************************************/

uint8_t _setup_t0period(uint32_t period_us, uint32_t* cycles, uint8_t* shift) {
  const uint32_t prescalar_values[5] = { 1, 8, 64, 256, 1024 };
  const uint8_t prescaler_codes[5] = {
      T0_PRESCALER_1,
      T0_PRESCALER_8,
      T0_PRESCALER_64,
      T0_PRESCALER_256,
      T0_PRESCALER_1024
  };
  static const uint32_t timer_width_bits = 8;

  for (int i = 0; i < 5; i++) {
    uint32_t p = prescalar_values[i];
    uint64_t max_cycles = 1UL << timer_width_bits; // pow(2, timer_width_bits)
    // +p/2 -> rounds up to the nearest int
    uint64_t request_cycles = ((uint64_t)period_us * 16 + p / 2) / p; // 16MHz * 1us -> 16
    if (request_cycles > max_cycles)
      continue;
    if (request_cycles == 0)
      return -1;
    *cycles = request_cycles - 1;
    *shift = prescaler_codes[i];
    return SUCCESS;
  }

  return INVALID_ARG;
}

uint8_t _setup_t1period(uint32_t period_us, uint32_t* cycles, uint8_t* shift) {
  const uint32_t prescalar_values[5] = { 1, 8, 64, 256, 1024 };
  const uint8_t prescaler_codes[5] = {
      T1_PRESCALER_1,
      T1_PRESCALER_8,
      T1_PRESCALER_64,
      T1_PRESCALER_256,
      T1_PRESCALER_1024
  };
  static const uint32_t timer_width_bits = 16;

  for (int i = 0; i < 5; i++) {
    uint32_t p = prescalar_values[i];
    uint64_t max_cycles = 1UL << timer_width_bits; // pow(2, timer_width_bits)
    // +p/2 -> rounds up to the nearest int
    uint64_t request_cycles = ((uint64_t)period_us * 16 + p / 2) / p; // 16MHz * 1us -> 16
    if (request_cycles > max_cycles)
      continue;
    if (request_cycles == 0)
      return -1;
    *cycles = request_cycles - 1;
    *shift = prescaler_codes[i];
    return 0;
  }

  return INVALID_ARG;
}

uint8_t _setup_t2period(uint32_t period_us, uint32_t* cycles, uint8_t* shift) {
  static const uint32_t prescalar_values[7] = { 1, 8, 32, 64, 128, 256, 1024 };
  const uint8_t prescaler_codes[7] = {
      T2_PRESCALER_1,
      T2_PRESCALER_8,
      T2_PRESCALER_32,
      T2_PRESCALER_64,
      T2_PRESCALER_128,
      T2_PRESCALER_256,
      T2_PRESCALER_1024
  };
  static const uint32_t timer_width_bits = 8;

  for (int i = 0; i < 7; i++) {
    uint32_t p = prescalar_values[i];
    uint64_t max_cycles = 1UL << timer_width_bits; // pow(2, timer_width_bits)
    // +p/2 -> rounds up to the nearest int
    uint64_t request_cycles = ((uint64_t)period_us * 16 + p / 2) / p; // 16MHz * 1us -> 16
    if (request_cycles > max_cycles)
      continue;
    if (request_cycles == 0)
      return -1;
    *cycles = request_cycles - 1;
    *shift = prescaler_codes[i];
    return SUCCESS;
  }

  return INVALID_ARG;
}

uint8_t setup_period(unsigned char timer, uint32_t period_us) {
  if (timer > 2)
    return INVALID_ARG;

  uint32_t cycles;
  uint8_t shift;

  if (timer == 0) {
    if (_setup_t0period(period_us, &cycles, &shift))
      return INVALID_ARG;

    config_clock(timer, 0);
    config_wgen(timer, T0_CTC_OUT);
  }

  if (timer == 1) {
    if (_setup_t1period(period_us, &cycles, &shift))
      return INVALID_ARG;

    config_clock(timer, 0);
    config_wgen(timer, T1_CTC_OUT);
  }

  if (timer == 2) {
    if (_setup_t2period(period_us, &cycles, &shift))
      return INVALID_ARG;

    config_clock(timer, 0);
    config_wgen(timer, T2_CTC_OUT);
  }

  config_compare(timer, CHANNEL_A, cycles);
  config_counter(timer, 0);
  config_clock(timer, shift);

  return SUCCESS;
}

/************************************************************************/
/* SIMPLE PWM FREQUENCIES                                               */
/************************************************************************/

// TOP=0xFF
uint8_t setup_pwm_simple(uint8_t timer, unsigned char channel, unsigned char prescaler, uint16_t duty_cycle_100pct)
{
  // TOP+1 overflows 8 bits, use 16 instead
  static const uint16_t TOP = 0xFF;

  // p) validate timer, chan, prescaler, dc
  if (timer > 2 || channel > 1 || duty_cycle_100pct > 10000)
    return INVALID_ARG;

  if ((timer == 0 || timer == 1) && prescaler > 5)
    return INVALID_ARG;

  if (timer == 2 && prescaler > 7)
    return INVALID_ARG;

  // 1) Stop clock
  if (timer == 0) config_clock(0, T0_STOPPED);
  if (timer == 1) config_clock(1, T1_STOPPED);
  if (timer == 2) config_clock(2, T2_STOPPED);

  // 2) Reset timer counter
  config_counter(timer, 0);

  // 3) Configure Fast PWM at TOP=0xFF
  if (timer == 0) config_wgen(0, T0_PWM_F);
  if (timer == 1) config_wgen(1, T1_PWM_F8);
  if (timer == 2) config_wgen(2, T2_PWM_F);

  // 4) Configure channel output pin
  if (duty_cycle_100pct == 0) config_chan(timer, channel, PWM_DISCONNECT);
  else config_chan(timer, channel, PWM_NINVERT);

  // 5) Configure duty cycle OCR = (DC)(TOP+1)
  uint16_t comp = min((uint32_t)duty_cycle_100pct * (TOP+1) / 10000, TOP);
  config_compare(timer, channel, comp);

  // 6) Configure frequency and start clock N = (1/(TOP+1)) * f_cpu/f_pwm
  config_clock(timer, prescaler);

  return SUCCESS;
}

/************************************************************************/
/* VARIABLE PWM                                                         */
/************************************************************************/

// Selects smallest valid prescaler for frequency accuracy and duty cycle resolution
uint8_t setup_pwm_freq(uint8_t timer, uint32_t freq_Hz, uint16_t duty_cycle_100pct)
{
  // p) Validate timer, frequency, dc
  if (timer > 2 || freq_Hz == 0 || duty_cycle_100pct > 10000)
    return INVALID_ARG;

  static const uint16_t P01[] = {1, 8, 64, 256, 1024};
  static const uint16_t P2[]  = {1, 8, 32, 64, 128, 256, 1024};

  static const uint8_t CLK01[] = {
    T0_PRESCALER_1,
    T0_PRESCALER_8,
    T0_PRESCALER_64,
    T0_PRESCALER_256,
    T0_PRESCALER_1024
  };

  static const uint8_t CLK2[] = {
    T2_PRESCALER_1,
    T2_PRESCALER_8,
    T2_PRESCALER_32,
    T2_PRESCALER_64,
    T2_PRESCALER_128,
    T2_PRESCALER_256,
    T2_PRESCALER_1024
  };

  // 1) Determine timer constraints
  uint16_t max_top = timer == 1 ? 0xFFFF : 0xFF;
  uint16_t min_top = timer == 1 ? 3 : 1;

  const uint16_t* P  = timer == 2 ? P2 : P01;
  const uint8_t* CLK = timer == 2 ? CLK2 : CLK01;
  uint8_t count     = timer == 2 ? 7 : 5;

  // 2) Determine optimal prescaler and TOP
  for (uint8_t i = 0; i < count; i++)
  {
    uint64_t denom = (uint64_t)P[i] * freq_Hz;
    uint32_t cycles = ((uint64_t)F_CPU + denom/2) / denom;

    if (cycles == 0)
      continue;

    uint32_t TOP = cycles - 1;

    if (TOP >= min_top && TOP <= max_top)
      return setup_pwm_variable(timer, CLK[i], TOP, duty_cycle_100pct);
  }

  return INVALID_ARG;
}

// TOP = OCR
uint8_t setup_pwm_variable(uint8_t timer, unsigned char prescaler, uint16_t TOP, uint16_t duty_cycle_100pct)
{
  // p) Validate timer, prescaler, TOP, dc
  if (timer > 2 || duty_cycle_100pct > 10000 || TOP == 0)
    return INVALID_ARG;

  if ((timer == 0 || timer == 1) && prescaler > 5)
    return INVALID_ARG;

  if (timer == 2 && prescaler > 7)
    return INVALID_ARG;

  if ((timer == 0 || timer == 2) && TOP > 0xFF)
    return INVALID_ARG;

  // 1) Stop clock
  if (timer == 0) config_clock(0, T0_STOPPED);
  if (timer == 1) config_clock(1, T1_STOPPED);
  if (timer == 2) config_clock(2, T2_STOPPED);

  // 2) Reset timer counter
  config_counter(timer, 0);

  // 3) Configure Fast PWM at TOP=OCRnA
  if (timer == 0) config_wgen(0, T0_PWM_F_OUT);
  if (timer == 1) config_wgen(1, T1_PWM_F_OUT);
  if (timer == 2) config_wgen(2, T2_PWM_F_OUT);

  // 4) Configure channel A as TOP
  config_chan(timer, CHANNEL_A, PWM_DISCONNECT);
  config_compare(timer, CHANNEL_A, TOP);

  // 5) Configure channel B output pin
  if (duty_cycle_100pct == 0) config_chan(timer, CHANNEL_B, PWM_DISCONNECT);
  else config_chan(timer, CHANNEL_B, PWM_NINVERT);

  // 6) Configure duty cycle OCR = (DC)(TOP+1)
  uint16_t comp = min(duty_cycle_100pct * ((uint32_t)TOP+1) / 10000, TOP);
  config_compare(timer, CHANNEL_B, comp);

  // 7) Configure frequency and start clock
  config_clock(timer, prescaler);

  return SUCCESS;
}