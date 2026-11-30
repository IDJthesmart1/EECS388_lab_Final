/******************************************************************************
 *   Header Includes
 *******************************************************************************/

extern "C" {
#include <stdint.h>
}

#include <Arduino.h>
#include "eecs_388_lib.hpp"
#include "minimal_timer_lib.hpp"

//------------------------------------------------------------------------------
// Constant definitions
//------------------------------------------------------------------------------

/*ServoMotor constants*/
#define SERVO_PULSE_MAX (2400)    /* 2400 us (2.4ms) */
#define SERVO_PULSE_MIN (544)     /* 544 us (0.544ms) */
#define SERVO_PERIOD    (20000)   /* 20000 us (20ms) */
#define MIN_ANGLE       (0)       /* degrees */
#define MAX_ANGLE       (180)     /* degrees */
// Speed assumes no load and slowest case of 4.8V
#define SERVO_SPEED     (2000)    /* 2000 us/deg (0.12 seconds per 60 degrees) */
//------------------------------------------------------------------------------
// Application specific definitions
//------------------------------------------------------------------------------
struct LED {
  uint8_t pin;
  uint8_t state; // 0 = off, 1 = on, 2 = flashing
};

LED red = { GPIO_11, false };
LED green = { GPIO_12, false };
volatile uint8_t red_flash_ticks = 0;
volatile bool red_flash_on = false;

struct Servo {
  int angle_state;
};

Servo steering = { MIN_ANGLE };

//-------------------------------------------------------------------------------

void turnOn(LED& led) {
  if (led.state == 2) {
    ctcm_stop(2);
  }
  gpio_write(led.pin, ON);
  led.state = 1;
}

void turnOff(LED& led) {
  if (led.state == 2) {
    ctcm_stop(2);
  }
  gpio_write(led.pin, OFF);
  led.state = 0;
}

void toggle(LED& led) {
  if (led.state == 0) {
    turnOn(led);
  } else {
    turnOff(led);
  }
}

void flash(LED& led) {
  if (led.state == 2) {
    return;
  }
  ctcm_stop(2);
  gpio_write(led.pin, OFF);
  led.state = 2;
  red_flash_ticks = 0;
  red_flash_on = false;
  TCNT2 = 0;
  TIFR2 = (1 << OCF2A);
  ctcm_init<2, 10000, false, true>();
}

const unsigned long pulse_range = SERVO_PULSE_MAX - SERVO_PULSE_MIN;
const unsigned long angle_range = MAX_ANGLE - MIN_ANGLE;


/******************************************************************************
 *   Function: setup() - Initializes the Arduino System
 *      Pre condition:
 *          Hardware must be properly connected (BMP180 sensors, etc.)
 *      Post condition:
 *          Runs initialization calls one time on power up
 *          UART is initialized for ser_printf()
 *          I2C is initialized for communication with BMP180
 *          calib_data is filled with calibration data from BMP180
 *******************************************************************************/
void setup() {
  uart_init();     // Initialize UART for serial communication

  sei();
  fpwm_init<1, 20000, true, true, 100>();

  //Setup Auto-break LEDs for Distance
  gpio_mode(GPIO_12, GPIO_OUTPUT); //GREEN
  gpio_mode(GPIO_11, GPIO_OUTPUT); //RED
}

volatile int8_t acceleration = 1; // global variable to track acceleration, measured in 0.2 mph per 1/50 of a second (1 mph per second)
// 1 = accelerating / no breaking, -1 = brake lightly, -2 = brake hard, -3 = must stop
/******************************************************************************
 *   Function: ISR(USART_RX_vect) - UART Receive Data Interrupt Service Routine
 *      Pre condition:
 *          uart_setup() has been executed and system is initialized
 *      Post condition:
 *          Reads the UART data register if and only if data has been received,
 *          and sets the LED states based on the received distance value
 *******************************************************************************/
ISR(USART_RX_vect) {
  // distance is now a value between 0 and 255 where each unit represents 2 cm
  // Valid range of 30 - 540 cm (technically, anything above 200 cm is considered "safe to proceed")
  uint8_t distance_received = UDR0; // Directly read the received byte from the UART data register
  if (distance_received > 100) {
    turnOn(green);
    turnOff(red);
    acceleration = 1;
  } else if (distance_received > 50) {
    turnOn(red);
    turnOn(green);
    acceleration = -1;
  } else if (distance_received > 30) {
    turnOn(red);
    turnOff(green);
    acceleration = -2;
  } else {
    flash(red);
    turnOff(green);
    acceleration = -3;
  }

}

/******************************************************************************
 *   Function: ISR(TIMER2_COMPA_vect) - Flashing LED Interrupt Service Routine
 *      Description:
 *          This function is called when Timer 2 matches its compare/TOP value.
 *          It is used to control the flashing of the red LED.
 *      Pre condition:
 *          Timer 2 is initialized
 *      Post condition:
 *          Flashes the red LED on and off
 *******************************************************************************/
ISR(TIMER2_COMPA_vect) {
  if (++red_flash_ticks < 10) {
    return;
  }

  red_flash_ticks = 0;
  red_flash_on = !red_flash_on;
  gpio_write(GPIO_11, red_flash_on ? ON : OFF);
}

#define TOP_SPEED 500 // 100 mph in 0.2 mph increments
volatile uint32_t speed = 0; // global variable to track speed, measured in 0.2mph increments

// Values for the angles from the lab sheet
const int ANGLE_VALUES[] = { 10, 25, 75, 45, 100, 40, 125, 15, 150, 50, 170 };

#define NUM_ANGLES 11
volatile int32_t current_angle_tenths = ANGLE_VALUES[0] * 10;
volatile uint32_t angle_index = 0;

// Acceleration: no breaking: 0 to 60 in 6 seconds, brake lightly: 60 to 0 in 6 seconds
//               brake hard: 60 to 0 in 3 seconds, must stop: 60 to 0 in 3 seconds
/******************************************************************************
 *   Function: ISR(TIMER1_CAPT_vect) - Servo PWM Interrupt Service Routine
 *      Description:
 *          This function is called every 20ms exactly (50 Hz),
 *          and updates the servo's duty cycle to the new calculated angle value
 *          The changes take effect exactly one period delayed
 *      Pre condition:
 *          timer 1 is initialized
 *      Post condition:
 *          Updates the speed variable based on the current acceleration value
 *******************************************************************************/
ISR(TIMER1_OVF_vect) {
  // Only possible values for acceleration are 1, -1, -2, and -3
  // Speed is anything from 0 to 500
  if (acceleration == 1 && speed < TOP_SPEED) {
    speed++; // Prevent speed from overflowing
  } else if (speed > 3) {
    speed = static_cast<uint32_t>(speed + acceleration); // Update speed based on the acceleration
  } else {
    // snap to zero if speed is less than or equal to 3 (0.6 mph)
    speed = 0; // Prevent speed from underflowing
  }

  // no speed do nothing.
  if (speed == 0) {
    return;
  }

  // 10 deg/tick at speed == 1, down to 1 deg/tick at TOP_SPEED
  int32_t step_tenths = 100 - ((int32_t)speed * 90) / TOP_SPEED;
  if (step_tenths < 10) step_tenths = 10;

  int32_t target_tenths = ANGLE_VALUES[angle_index] * 10;
  int32_t diff = target_tenths - current_angle_tenths;

  if (diff > step_tenths) {
    current_angle_tenths += step_tenths;
  } else if (diff < -step_tenths) {
    current_angle_tenths -= step_tenths;
  } else {
    current_angle_tenths = target_tenths;
    angle_index = (angle_index + 1) % NUM_ANGLES;
  }

  int32_t deg = current_angle_tenths / 10;
  if (deg < MIN_ANGLE) deg = MIN_ANGLE;
  if (deg > MAX_ANGLE) deg = MAX_ANGLE;

  uint32_t pulse_us = SERVO_PULSE_MIN +
    ((uint32_t)deg * pulse_range) / angle_range;
  fpwm_update_us<1>(pulse_us);
}

/******************************************************************************
 *   Function: loop() - Main execution loop
 *      Pre condition:
 *          setup() has been executed and system is initialized
 *      Post condition:
 *          Performs a single iteration of the system's function
 *          Repeates indefinetely unless the board is reset or powered off
 *******************************************************************************/
void loop() {
  /*
  / 15.9.2 Clear Timer on Compare Match Mode, and 15.9.3 Fast PWM Mode are available
  /
  / Plan:
  /
  / UART communication: LiDAR reading will be triggered by receive complete interrupt,
  / from the LiDAR sensor to Arduino1, and then from Arduino1 to Arduino2.
  /
  / Break control: The LED state will be set in the same ISR that reads the data line,
  / so the state changes as soon as possible and the data never has to be stored in memory.
  / A CTCM Timer will control the red pin directly when flashing,
  / but loses control in any other state.
  / The rest of the time changes will be standard GPIO writes.
  /
  / Servo control: CTC Timer with 20ms period will control the pin directly,
  / an ISR will only trigger at the end of the period,
  / and update the compare match register with the new duty cycle every 20ms.
  /
  / Speed simulation: A global int will track "speed."
  / We need to determine reasonable acceleration and deceleration rates to hardcode.
  / Once that is done a CTCM timer can run a ISR at consistant intervals to update the speed variable,
  / according to the amount of breaking being applied. The speed will also scale the steering speed,
  / so that the servo will not turn as fast at high speeds.
  /
  /
  / LED flashing timer: Mode: CTC, Period: 100ms, Duty cycle: 50%
  / Servo PWM timer: Mode: Fast PWM, Period: 20ms, Duty cycle: set to the calculated angle, ISR: Update the duty cycle every iteration.
  /
  / Speed will scale the servo speed so that the steering will be faster at low speeds and slower at high speeds.
  / The servo angle represents the absolute angle of the car, and it takes longer to turn at high speeds. - Approved by TA
  */

}
