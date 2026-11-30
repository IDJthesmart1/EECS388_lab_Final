#include <Arduino.h>
#include "timer.h"
#include "eecs_388_lib.h"

void loop() { }

void setup()
{
  uart_init();

  unsigned char pin;
  setup_pwm_freq(1, 50, 750);
  get_timer_pin(1, CHANNEL_B, &pin);
  gpio_mode(pin, GPIO_OUTPUT);
  ser_printf("Setup servo on pin: %d", pin);

  config_interrupt(1, COUNTER_OVERFLOW, ALLOW_INTERRUPT);
  enable_interrupt();

  return;
}

#define SERVO_MIN_DC    (500)   // 0.01%
#define SERVO_MAX_DC    (1000)  // 0.01%
#define SERVO_MAX_SPEED (500)   // deg/s
#define SERVO_MIN_SPEED (50)    // deg/s
#define SERVO_PERIOD_US (20000) // us
#define SERVO_MAX_ANGLE (180)   // deg

#define TOP_SPEED       (500)   // 5 * mph

const uint8_t ANGLE_VALUES[11] = {10, 25, 75, 45, 100, 40, 125, 15, 150, 50, 170};
const uint8_t ANGLE_COUNT = 11;

volatile uint16_t speed = 1;

ISR(TIMER1_OVF_vect)
{
  static uint8_t index = 0;
  static int16_t current_angle = 0;

  // Higher vehicle speed => slower servo rotation
  uint16_t clamped_speed = min(speed, TOP_SPEED);

  // scale servo angular velocity by normalized vehicle speed
  uint16_t servo_speed = SERVO_MAX_SPEED - ((uint32_t) clamped_speed * (SERVO_MAX_SPEED - SERVO_MIN_SPEED) / TOP_SPEED);
  int16_t step = (uint32_t) servo_speed * SERVO_PERIOD_US / 1000000UL;

  int16_t target_angle = ANGLE_VALUES[index];

  // Move towards target angle
  if (current_angle < target_angle)
    current_angle = min(current_angle + step, target_angle);
  else if (current_angle > target_angle)
    current_angle = max(current_angle - step, target_angle);

  // Convert angle to duty cycle
  uint32_t dc = SERVO_MIN_DC + (uint32_t)current_angle * (SERVO_MAX_DC - SERVO_MIN_DC) / SERVO_MAX_ANGLE;

  // Check TOP value
  uint16_t TOP = 0;
  get_compare(1, CHANNEL_A, &TOP);

  // set new compare value (controlls DC)
  uint16_t compare = dc * (TOP + 1UL) / 10000 - 1; 
  config_compare(1, CHANNEL_B, compare);

  // Advance when target is reached
  if (current_angle == target_angle)
    index = (index + 1) % ANGLE_COUNT;
}