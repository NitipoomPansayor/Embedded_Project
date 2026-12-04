#ifndef SENSOR_LOGIC_H
#define SENSOR_LOGIC_H

/* Sensor decisions without hardware access, so they are unit-tested on the PC (stm32/tests).
   beam.c and ultrasonic.c feed them real readings. */

#include <stdbool.h>
#include <stdint.h>

/* ---- Debounce: the output changes only after `need` samples in a row disagree with it ---- */
typedef struct
{
  bool state;
  uint8_t streak;
} debounce_t;

void debounce_init(debounce_t *d, bool state);
bool debounce_update(debounce_t *d, bool raw, uint8_t need);

/* ---- Beam ---- */
/* Blocked when the reading is closer to the room-light (ambient) level than to the lit level,
   i.e. past the midpoint. Works whether more light gives a higher or a lower ADC value. */
bool beam_sample_blocked(uint16_t reading, uint16_t lit, uint16_t ambient);
/* The beam can only be trusted if lit and ambient are far enough apart (else: misaligned). */
bool beam_levels_ok(uint16_t lit, uint16_t ambient, uint16_t min_gap);

/* Slow running average with integer math: value moves 1/2^shift of the way to each sample. */
typedef struct
{
  uint32_t acc; /* value << shift */
  uint8_t shift;
} ema_t;

void ema_init(ema_t *e, uint16_t value, uint8_t shift);
void ema_add(ema_t *e, uint16_t sample);
uint16_t ema_value(const ema_t *e);

/* ---- Beam tracker: the beam's run-time decisions, fed one LDR reading per sample ----
   beam.c does the hardware (laser, ADC, timing of the laser-off window) and asks this what
   to do. */
typedef enum
{
  BEAM_ACTION_NONE,
  BEAM_ACTION_MEASURE_AMBIENT /* turn the laser off now and measure room light */
} beam_action_t;

typedef struct
{
  ema_t lit;
  uint16_t ambient;
  debounce_t blocked;
  uint32_t last_ambient_ms;
  uint32_t blocked_since_ms;
  bool relearn_lit; /* re-learn the lit level after the next ambient measurement */
  /* Always-on laser mode (BEAM_LASER_SWITCHED 0) */
  bool always_on;
  bool have_old_lit; /* lit level before a stuck re-learn, restored if readings come back to it */
  uint16_t old_lit;
  uint16_t dark;     /* last reading while blocked (shown as "amb" in the trace), 0 = none yet */
} beam_tracker_t;

/* Switched laser: ambient measured with the laser off, lit with it on. */
void beam_tracker_init(beam_tracker_t *t, uint16_t ambient, uint16_t lit, uint32_t now_ms);
/* Always-on laser: only the lit level is known. sample() then never asks for an ambient
   measurement, blocked = the reading is BEAM_BLOCK_DELTA or more away from lit, and the beam is
   always considered aligned. */
void beam_tracker_init_always_on(beam_tracker_t *t, uint16_t lit, uint32_t now_ms);
uint16_t beam_tracker_dark(const beam_tracker_t *t);
beam_action_t beam_tracker_sample(beam_tracker_t *t, uint16_t reading, uint32_t now_ms);
/* Result of the laser-off window. */
void beam_tracker_set_ambient(beam_tracker_t *t, uint16_t ambient, uint32_t now_ms);
/* After the laser is back on: true if the lit level must be measured again from scratch. */
bool beam_tracker_wants_lit_relearn(const beam_tracker_t *t);
/* A freshly measured lit level (average of unbroken-beam readings). Clears the blocked state. */
void beam_tracker_seed_lit(beam_tracker_t *t, uint16_t lit);
bool beam_tracker_blocked(const beam_tracker_t *t);
bool beam_tracker_aligned(const beam_tracker_t *t);
uint16_t beam_tracker_lit(const beam_tracker_t *t);

/* ---- Ultrasonic ---- */
#define US_NO_ECHO (-1)

/* HC-SR04 echo pulse width (µs) to distance (cm). Widths outside the sensor's 2-400 cm range
   (US_ECHO_MIN_US..US_ECHO_MAX_US) can only be glitches and return US_NO_ECHO. */
int32_t us_echo_to_cm(uint32_t pulse_us);
/* Blocked when something is at least `margin_cm` closer than the empty-doorway baseline.
   No echo (US_NO_ECHO) counts as clear. */
bool us_sample_blocked(int32_t distance_cm, uint16_t baseline_cm, uint16_t margin_cm);

typedef struct
{
  uint32_t sum_cm;
  uint8_t valid;
  uint8_t total;
} us_baseline_t;

void us_baseline_reset(us_baseline_t *b);
void us_baseline_add(us_baseline_t *b, int32_t distance_cm);
/* True with the average of the valid pings if at least `min_valid` of them had an echo. */
bool us_baseline_result(const us_baseline_t *b, uint8_t min_valid, uint16_t *baseline_cm);

#endif /* SENSOR_LOGIC_H */
