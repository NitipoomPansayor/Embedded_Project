#ifndef COUNTER_H
#define COUNTER_H

/* Direction state machine and people count (docs/system_architecture.md section 4.4).
   Pure logic: no HAL, so it is unit-tested on the PC (stm32/tests). */

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
  COUNTER_IDLE,       /* both sensors clear */
  COUNTER_WAIT_US,    /* beam (corridor side) went first: waiting for the ultrasonic = IN */
  COUNTER_WAIT_BEAM,  /* ultrasonic (room side) went first: waiting for the beam = OUT */
  COUNTER_WAIT_CLEAR  /* waiting for both sensors to be clear for CLEAR_HOLD_MS */
} counter_state_t;

typedef enum
{
  COUNTER_EV_NONE,
  COUNTER_EV_IN,          /* count went up */
  COUNTER_EV_OUT,         /* count went down */
  COUNTER_EV_OUT_AT_ZERO, /* an OUT while the count was 0: ignored (FR-4) */
  COUNTER_EV_TIMEOUT      /* the second sensor never triggered: ignored (FR-3) */
} counter_event_t;

typedef struct
{
  counter_state_t state;
  uint32_t state_since_ms;
  bool clear_timing;
  uint32_t clear_since_ms;
  uint16_t count;
  uint16_t capacity; /* 0 = not set */
} counter_t;

void counter_init(counter_t *c, uint16_t count);

/* Feed the current (debounced) sensor states. Call often (every loop pass). */
counter_event_t counter_update(counter_t *c, bool beam_blocked, bool us_blocked, uint32_t now_ms);

/* Admin correction / restore (SET) and the B1 reset. Clamped to COUNT_MAX. */
void counter_set(counter_t *c, uint16_t count);
void counter_set_capacity(counter_t *c, uint16_t capacity);

uint16_t counter_count(const counter_t *c);
/* LD2 rule (FR-7): count >= capacity, only when a capacity is set. */
bool counter_is_full(const counter_t *c);
const char *counter_state_name(counter_state_t s);

#endif /* COUNTER_H */
