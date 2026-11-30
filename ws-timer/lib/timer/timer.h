/************************************************************************/
/*                                                                      */
/* NAME:    timer.h                                                     */
/* AUTHOR:  William Sierra                                              */
/* DESC:    High-level helper methods and timer control                 */
/*                                                                      */
/************************************************************************/

#ifndef TIMER_HL_API
#define TIMER_HL_API

#include <timerctrl.h>

/************************************************************************/
/* GLOBAL TIMER CONTROL                                                 */
/************************************************************************/

void enable_interrupt();
void disable_interrupt();

/************************************************************************/
/* TIMER CONTROLS                                                       */
/************************************************************************/

uint8_t setup_period(unsigned char timer, uint32_t period_us);

/************************************************************************/
/* SIMPLE PWM FREQUENCIES                                               */
/************************************************************************/

#define T01_FREQ_62_5_KHZ   T0_PRESCALER_1
#define T01_FREQ_7_81_KHZ   T0_PRESCALER_8
#define T01_FREQ_976_HZ     T0_PRESCALER_64
#define T01_FREQ_244_HZ     T0_PRESCALER_256
#define T01_FREQ_61_HZ      T0_PRESCALER_1024

#define T2_FREQ_62_5_KHZ    T2_PRESCALER_1
#define T2_FREQ_7_81_KHZ    T2_PRESCALER_8
#define T2_FREQ_1_95_KHZ    T2_PRESCALER_32
#define T2_FREQ_976_HZ      T2_PRESCALER_64
#define T2_FREQ_488_HZ      T2_PRESCALER_128
#define T2_FREQ_244_HZ      T2_PRESCALER_256
#define T2_FREQ_61_HZ       T2_PRESCALER_1024

// TOP=0xFF
uint8_t setup_pwm_simple(uint8_t timer, unsigned char channel, unsigned char prescaler, uint16_t duty_cycle_100pct);

/************************************************************************/
/* VARIABLE PWM                                                         */
/************************************************************************/

// Generalized PWM frequency configuration
uint8_t setup_pwm_freq(uint8_t timer, uint32_t freq_Hz, uint16_t duty_cycle_100pct);

// TOP=OCRnA, DC controlled by OCRnB
uint8_t setup_pwm_variable(uint8_t timer, unsigned char prescaler, uint16_t TOP, uint16_t duty_cycle_100pct);

#endif