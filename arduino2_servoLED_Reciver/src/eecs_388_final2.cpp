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
#define SERVO_SPEED     (2000)    /* 2000 us/deg (0.12 seconds per 60 degrees) (10 deg / 20 ms) */
//------------------------------------------------------------------------------
// Application specific definitions
//------------------------------------------------------------------------------

enum LEDMode : uint8_t {
  LED_OFF,
  LED_ON,
  LED_FLASHING
};
struct LED {
  uint8_t pin;
  LEDMode state;
};

LED red = { GPIO_11, LED_OFF };
LED green = { GPIO_12, LED_OFF };
volatile uint8_t red_flash_ticks = 0;
volatile bool red_flash_on = false;

struct Servo {
  int angle_state;
};

Servo steering = { MIN_ANGLE };

//-------------------------------------------------------------------------------

void turnOn(LED& led) {
  if (led.state == LED_FLASHING) {
    ctcm_stop(2);
  }
  gpio_write(led.pin, ON);
  led.state = LED_ON;
}

void turnOff(LED& led) {
  if (led.state == LED_FLASHING) {
    ctcm_stop(2);
  }
  gpio_write(led.pin, OFF);
  led.state = LED_OFF;
}

void toggle(LED& led) {
  if (led.state == LED_OFF) {
    turnOn(led);
  } else {
    turnOff(led);
  }
}

void flash(LED& led) {
  if (led.state == LED_FLASHING) {
    return;
  }
  ctcm_stop(2);
  gpio_write(led.pin, OFF);
  led.state = LED_FLASHING;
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
 *          UART, LED, and servo hardware must be properly connected
 *      Post condition:
 *          Runs initialization calls one time on power up
 *          UART is initialized for serial communication
 *          Timer 1 is initialized as a 20 ms Fast PWM output
 *          Green and red LED GPIO pins are configured as outputs
 *******************************************************************************/
void setup() {
  uart_init();     // Initialize UART for serial communication

  sei();
  fpwm_init<1, 20000, true, true, 100>();

  //Setup Auto-break LEDs for Distance
  gpio_mode(GPIO_12, GPIO_OUTPUT); //GREEN
  gpio_mode(GPIO_11, GPIO_OUTPUT); //RED
}

volatile int8_t acceleration = 1; // Acceleration state in speed units per 20 ms Timer 1 update
// 1 = accelerate, -1 = brake lightly, -2 = brake hard, -3 = brake urgently
/******************************************************************************
 *   Function: ISR(USART_RX_vect) - UART Receive Data Interrupt Service Routine
 *      Pre condition:
 *          uart_init() has been executed and the system is initialized
 *      Post condition:
 *          Reads the UART data register if and only if data has been received,
 *          and updates the LED states and acceleration based on the distance byte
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
 *          Timer 2 generates a 10 ms compare event while the red LED is flashing.
 *          The event ISR counts ten events before toggling the red LED.
 *      Pre condition:
 *          Timer 2 is initialized in CTC mode with the red LED in flashing mode
 *      Post condition:
 *          The red LED flashes with approximately 100 ms spent on, then spent off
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
// Speed will scale the servo speed so that the steering will be faster at low speeds and slower at high speeds.
// The servo angle represents the absolute angle of the car, and it takes longer to turn at high speeds

// Values for the angles from the lab sheet
const int ANGLE_VALUES[] = { 10, 25, 75, 45, 100, 40, 125, 15, 150, 50, 170 };

#define NUM_ANGLES 11
volatile int32_t current_angle_tenths = ANGLE_VALUES[0] * 10;
volatile uint32_t angle_index = 0;

// Acceleration: Comparable to an average economy sedan
//               no breaking: 0 to 60 mph in 6 seconds
//               brake lightly: 60 to 0 mph in 6 seconds
//               brake hard: 60 to 0 mph in 3 seconds
//               must stop: 60 to 0 mph in 2 seconds
/******************************************************************************
 *   Function: ISR(TIMER1_OVF_vect) - Servo PWM Interrupt Service Routine
 *      Description:
 *          This function is called when Timer 1 reaches TOP every 20 ms (50 Hz).
 *          It updates the simulated speed and interpolates toward the next angle,
 *          then updates the servo pulse width for the following PWM period.
 *      Pre condition:
 *          Timer 1 is initialized in Fast PWM mode
 *      Post condition:
 *          Updates speed and moves the current servo angle toward the next target
 *******************************************************************************/
ISR(TIMER1_OVF_vect) {
  // Only possible values for acceleration are 1, -1, -2, and -3
  // Speed is anything from 0 to 500
  if (acceleration == 1 && speed < TOP_SPEED) {
    speed++; // Prevent speed from overflowing
  } else if (speed > 3) {
    speed = static_cast<uint32_t>(speed + acceleration); // Update speed based on the acceleration
  } else {
    // snap to zero if decelerating and speed is less than or equal to 3 (0.6 mph)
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

  uint32_t pulse_us = SERVO_PULSE_MIN + ((uint32_t)deg * pulse_range) / angle_range;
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
  / Implementation details:
  /
  / UART communication: A byte is received by USART RX complete interrupt.
  / The byte represents the LiDAR distance and is sent from the LiDAR sensor to Arduino1,
  / and then from Arduino1 to Arduino2.
  /
  / Brake control: The LED state and acceleration value are updated directly in the
  / same ISR that reads the LiDAR data, so these updates happen as soon as the data is received.
  / Timer 2 is used only for 10 ms red-LED flash timing; it does not directly drive the pin.
  / GPIO writes from software had to be used because all timers have a maximum period shorter than 100 ms.
  /
  / Servo control: Timer 1 uses Fast PWM with a 20 ms period on GPIO_10.
  / At every Timer 1 overflow, the ISR updates simulated speed and servo angle,
  / and updates the output compare value for the following PWM period.
  / This allows the servo to move slower than it's maximum speed,
  / by asking it to move a smaller distance each 20 ms.
  /
  / Speed simulation: The speed is a global uint32_t corresponding to 0.2 mph increments.
  / Acceleration is set by the USART ISR, and Timer 1 updates speed every 20 ms.
  / Speed scales the steering step from 10 degrees per 20 ms just before stopping to
  / 1 degree per 20 ms at the 100 mph maximum.
  /
  / LED flashing timer: Timer 2 CTC, 10 ms compare interval; the ISR manually toggles GPIO_11
  / after every ten intervals, producing approximately 100 ms on/off phases.
  / Servo PWM timer: Timer 1 Fast PWM, 20 ms period; pulse width is calculated
  / from the clamped servo angle and updated every period.
  */

}
