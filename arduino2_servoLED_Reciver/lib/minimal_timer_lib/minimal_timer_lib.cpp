extern "C" {
#include <stdint.h>
}

#include <avr/io.h>
#include <avr/interrupt.h>

#include "minimal_timer_lib.hpp"

// Everything in this anonymous namespace has a scope of this file only
namespace {

  enum TimerMode : uint8_t {
    TIMER_OFF,
    TIMER_CTC,
    TIMER_FPWM
  };

  volatile TimerMode timer_modes[3] = {
    TIMER_OFF,
    TIMER_OFF,
    TIMER_OFF
  };

//------------------------------------------------------------------------------
// Register configuration functions (no input validation, for internal use only)
//------------------------------------------------------------------------------

// 16-bit registers can be interrupted between bytes
// we need to disable dealing with interrupts while reading/writing
// interrupt flags can stil be set, and they are delt with when SREG is restored
static inline uint16_t get_16_bit_register(volatile uint16_t* reg) {
  uint8_t oldSREG = SREG;
  cli();
  const uint16_t value = *reg;
  SREG = oldSREG;
  return value;
}
static inline void set_16_bit_register(volatile uint16_t* reg, uint16_t value) {
  uint8_t oldSREG = SREG;
  cli();
  *reg = value;
  SREG = oldSREG;
}

// Set the waveform generation mode (WGM)
  void config_mode(uint8_t timer_id, uint8_t mode) {
    if (timer_id == 0) {
      TCCR0A = (TCCR0A & ~0b11) | (mode & 0b11);
      TCCR0B = (TCCR0B & ~0b1000) | ((mode & 0b100) << 1);
    } else if (timer_id == 1) {
      TCCR1A = (TCCR1A & ~0b11) | (mode & 0b11);
      TCCR1B = (TCCR1B & ~0b11000) | ((mode & 0b1100) << 1);
    } else {
      TCCR2A = (TCCR2A & ~0b11) | (mode & 0b11);
      TCCR2B = (TCCR2B & ~0b1000) | ((mode & 0b100) << 1);
    }
  }

  // Output Compare Channel A: Set the clock TOP register determining the ticks per period
  void config_top(uint8_t timer_id, uint16_t total_ticks) {
    if (timer_id == 0) {
      OCR0A = static_cast<uint8_t>(total_ticks);
    } else if (timer_id == 1) {
      set_16_bit_register(&OCR1A, total_ticks);
    } else {
      OCR2A = static_cast<uint8_t>(total_ticks);
    }
  }

  // WATCH OUT: compare match happens the moment when ticks passed > counter
  // i.e. ticks_on = counter + 1
  // Output Compare Channel B: Set the compare register for channel B
  void config_compare(uint8_t timer_id, uint16_t counter) {
    if (timer_id == 0) {
      OCR0B = static_cast<uint8_t>(counter);
    } else if (timer_id == 1) {
      set_16_bit_register(&OCR1B, counter);
    } else {
      OCR2B = static_cast<uint8_t>(counter);
    }
  }

  // Set the channel/pin configuration
  void config_channel(uint8_t timer_id, uint8_t ctrl) {
    // ctrl: 0bXXXX first two bits = channel A, second two bits = channel B
    //       0b00 = disconnected, 0b01 = toggle, 0b10 = set low
    if (timer_id == 0) {
      TCCR0A = (TCCR0A & ~0b11110000) | (ctrl << 4);
      DDRD = (DDRD & ~(1 << PD6)) | (!!(ctrl & 0b1100) << PD6); // Set GPIO_6 as output
      DDRD = (DDRD & ~(1 << PD5)) | (!!(ctrl & 0b0011) << PD5); // Set GPIO_5 as output
    } else if (timer_id == 1) {
      TCCR1A = (TCCR1A & ~0b11110000) | (ctrl << 4);
      DDRB = (DDRB & ~(1 << PB1)) | (!!(ctrl & 0b1100) << PB1); // Set GPIO_9 to output
      DDRB = (DDRB & ~(1 << PB2)) | (!!(ctrl & 0b0011) << PB2); // Set GPIO_10 as output
    } else {
      TCCR2A = (TCCR2A & ~0b11110000) | (ctrl << 4);
      DDRB = (DDRB & ~(1 << PB3)) | (!!(ctrl & 0b1100) << PB3); // Set GPIO_11 as output
      DDRD = (DDRD & ~(1 << PD3)) | (!!(ctrl & 0b0011) << PD3); // Set GPIO_3 as output
    }
  }

  // Set the prescaler and immediately start the timer
  void config_scaler(uint8_t timer_id, uint8_t ctrl) {
    if (timer_id == 0) {
      TCCR0B = (TCCR0B & ~0b111) | (ctrl);
    } else if (timer_id == 1) {
      TCCR1B = (TCCR1B & ~0b111) | (ctrl);
    } else {
      TCCR2B = (TCCR2B & ~0b111) | (ctrl);
    }
  }

  void config_interrupt(uint8_t timer_id, bool enable) {
    if (timer_id == 0) {
      if (enable) TIFR0 |= (1 << OCF0A); // Clear pending interrupt flag
      TIMSK0 = (TIMSK0 & ~(1 << OCIE0A)) | (enable << OCIE0A);
    } else if (timer_id == 1) {
      if (enable) TIFR1 |= (1 << OCF1A);
      TIMSK1 = (TIMSK1 & ~(1 << OCIE1A)) | (enable << OCIE1A);
    } else {
      if (enable) TIFR2 |= (1 << OCF2A);
      TIMSK2 = (TIMSK2 & ~(1 << OCIE2A)) | (enable << OCIE2A);
    }
  }

  void config_value(uint8_t timer_id, uint16_t value = 0) {
    if (timer_id == 0) {
      TCNT0 = static_cast<uint8_t>(value);
    } else if (timer_id == 1) {
      set_16_bit_register(&TCNT1, value);
    } else {
      TCNT2 = static_cast<uint8_t>(value);
    }
  }

//------------------------------------------------------------------------------
// Runtime helper functions
//------------------------------------------------------------------------------

  struct Config {
    uint16_t ticks;
    uint8_t scaler_shift;
  };

  Config read_current_config(uint8_t timer_id) {
    uint8_t clock_select;
    Config config;
    if (timer_id == 0) {
      config.ticks = OCR0A;
      clock_select = TCCR0B & 0b111;
      switch (clock_select) {
      case 1: config.scaler_shift = 0; break;
      case 2: config.scaler_shift = 3; break;
      case 3: config.scaler_shift = 6; break;
      case 4: config.scaler_shift = 8; break;
      case 5: config.scaler_shift = 10; break;
      default: config.scaler_shift = 0; // Prescaler set to invalid value
      }
    } else if (timer_id == 1) {
      config.ticks = get_16_bit_register(&OCR1A);
      clock_select = TCCR1B & 0b111;
      switch (clock_select) {
      case 1: config.scaler_shift = 0; break;
      case 2: config.scaler_shift = 3; break;
      case 3: config.scaler_shift = 6; break;
      case 4: config.scaler_shift = 8; break;
      case 5: config.scaler_shift = 10; break;
      default: config.scaler_shift = 0;
      }
    } else {
      config.ticks = OCR2A;
      clock_select = TCCR2B & 0b111;
      switch (clock_select) {
      case 1: config.scaler_shift = 0; break;
      case 2: config.scaler_shift = 3; break;
      case 3: config.scaler_shift = 5; break;
      case 4: config.scaler_shift = 6; break;
      case 5: config.scaler_shift = 7; break;
      case 6: config.scaler_shift = 8; break;
      case 7: config.scaler_shift = 10; break;
      default: config.scaler_shift = 0;
      }
    }

    return config;
  }

} // anonymous namespace

//------------------------------------------------------------------------------
// Entry points used by the header templates (the library's only external symbols)
//------------------------------------------------------------------------------

namespace timer_detail {
  bool ctcm_init(uint8_t timer_id, uint8_t mode, uint16_t ticks, uint8_t scaler_code, uint8_t channel_code, bool interrupt) {
    if (timer_modes[timer_id] != TIMER_OFF) {
      return false;
    }

    config_mode(timer_id, mode);
    config_top(timer_id, ticks);
    config_compare(timer_id, 0);
    config_channel(timer_id, channel_code);
    config_interrupt(timer_id, interrupt);
    config_scaler(timer_id, scaler_code);

    timer_modes[timer_id] = TIMER_CTC;
    return true;
  }

  bool fpwm_init(uint8_t timer_id, uint8_t mode, uint16_t ticks, uint16_t ticks_on, uint8_t scaler_code, bool interrupt) {
    if (timer_modes[timer_id] != TIMER_OFF) {
      return false;
    }

    config_mode(timer_id, mode);
    config_top(timer_id, ticks);
    config_compare(timer_id, ticks_on - 1);
    config_channel(timer_id, 0b0010); // PWM must have a channel on
    config_interrupt(timer_id, interrupt);
    config_scaler(timer_id, scaler_code);

    timer_modes[timer_id] = TIMER_FPWM;
    return true;
  }

  bool fpwm_update_ds(uint8_t timer_id, uint8_t duty_cycle) {
    if (timer_modes[timer_id] != TIMER_FPWM || duty_cycle == 0 || duty_cycle >= 200) {
      return false;
    }
    Config config = read_current_config(timer_id);

    // FPWM starts on then turns off at the compare match
    const uint16_t ticks_on = ds_to_ticks_on(duty_cycle, config.ticks);
    if (ticks_on == 0 || ticks_on >= config.ticks) {
      return false;
    }
    config_compare(timer_id, ticks_on - 1);

    return true;
  }

  bool fpwm_update_us(uint8_t timer_id, uint32_t pulse_us) {
    if (timer_modes[timer_id] != TIMER_FPWM || pulse_us == 0) {
      return false;
    }
    Config config = read_current_config(timer_id);

    // FPWM starts on then turns off at the compare match
    const uint16_t ticks_on = us_to_ticks(pulse_us, config.scaler_shift);
    if (ticks_on == 0 || ticks_on >= config.ticks) {
      return false;
    }
    config_compare(timer_id, ticks_on - 1);

    return true;
  }

  void timer_stop(uint8_t timer_id) {
    config_interrupt(timer_id, false); // Disable interrupts
    config_scaler(timer_id, 0b000); // Stop the timer
    config_channel(timer_id, 0b0000); // Disconnect output pin
    config_top(timer_id, 0); // Reset the TOP register to 0
    config_compare(timer_id, 0); // Reset the compare register to 0
    config_value(timer_id, 0); // Reset the counter to 0
    config_mode(timer_id, 0); // Reset the mode to default

    timer_modes[timer_id] = TIMER_OFF;
  }
} // namespace timer_detail