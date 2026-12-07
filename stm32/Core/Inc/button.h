#ifndef BUTTON_H
#define BUTTON_H

/* B1 (blue button) press classifier: debounced, short press vs. long hold.
   Pure logic: no HAL, unit-tested on the PC (stm32/tests). */

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
  BUTTON_EV_NONE,
  BUTTON_EV_SHORT, /* released before BUTTON_LONG_MS: switch to the next room */
  BUTTON_EV_LONG   /* held for BUTTON_LONG_MS: reset the count (fires while still held) */
} button_event_t;

typedef struct
{
  bool raw_last;
  uint32_t raw_change_ms;
  bool pressed;          /* debounced state */
  uint32_t pressed_at_ms;
  bool long_fired;
} button_t;

void button_init(button_t *b);
/* Feed the raw pin state (true = pressed) every loop pass. */
button_event_t button_update(button_t *b, bool raw_pressed, uint32_t now_ms);

#endif /* BUTTON_H */
