#include "button.h"
#include "app_config.h"

void button_init(button_t *b)
{
  b->raw_last = false;
  b->raw_change_ms = 0;
  b->pressed = false;
  b->pressed_at_ms = 0;
  b->long_fired = false;
}

button_event_t button_update(button_t *b, bool raw_pressed, uint32_t now_ms)
{
  if (raw_pressed != b->raw_last)
  {
    b->raw_last = raw_pressed;
    b->raw_change_ms = now_ms;
    return BUTTON_EV_NONE;
  }
  if (raw_pressed != b->pressed && (now_ms - b->raw_change_ms) >= BUTTON_DEBOUNCE_MS)
  {
    b->pressed = raw_pressed;
    if (raw_pressed)
    {
      b->pressed_at_ms = b->raw_change_ms;
      b->long_fired = false;
      return BUTTON_EV_NONE;
    }
    /* Released: a short press, unless the long hold already fired. */
    return b->long_fired ? BUTTON_EV_NONE : BUTTON_EV_SHORT;
  }
  if (b->pressed && !b->long_fired && (now_ms - b->pressed_at_ms) >= BUTTON_LONG_MS)
  {
    b->long_fired = true;
    return BUTTON_EV_LONG;
  }
  return BUTTON_EV_NONE;
}
