#include "unit.h"
#include "app_config.h"
#include "button.h"

/* Holds the raw pin at `pressed` from `from` to (not incl.) `to` in 10 ms steps; returns the
   last event that wasn't NONE. */
static button_event_t hold_pin(button_t *b, bool pressed, uint32_t from, uint32_t to)
{
  button_event_t last = BUTTON_EV_NONE;
  for (uint32_t t = from; t < to; t += 10)
  {
    button_event_t ev = button_update(b, pressed, t);
    if (ev != BUTTON_EV_NONE) last = ev;
  }
  return last;
}

static void short_press_is_next_room(void)
{
  button_t b;
  button_init(&b);
  CHECK_EQ(hold_pin(&b, false, 0, 100), BUTTON_EV_NONE);
  CHECK_EQ(hold_pin(&b, true, 100, 400), BUTTON_EV_NONE);    /* nothing while held briefly */
  CHECK_EQ(hold_pin(&b, false, 400, 600), BUTTON_EV_SHORT);  /* fires on release */
}

static void long_hold_fires_once_while_held(void)
{
  button_t b;
  button_init(&b);
  hold_pin(&b, false, 0, 100);
  CHECK_EQ(hold_pin(&b, true, 100, 100 + BUTTON_LONG_MS - 100), BUTTON_EV_NONE);
  CHECK_EQ(hold_pin(&b, true, 100 + BUTTON_LONG_MS - 100, 100 + BUTTON_LONG_MS + 200), BUTTON_EV_LONG);
  CHECK_EQ(hold_pin(&b, true, 100 + BUTTON_LONG_MS + 200, 5000), BUTTON_EV_NONE); /* only once */
  CHECK_EQ(hold_pin(&b, false, 5000, 5200), BUTTON_EV_NONE);   /* release after long: no SHORT */
}

static void bounce_is_ignored(void)
{
  button_t b;
  button_init(&b);
  hold_pin(&b, false, 0, 100);
  for (uint32_t t = 100; t < 140; t += 10) CHECK_EQ(button_update(&b, (t / 10) % 2 == 0, t), BUTTON_EV_NONE);
  CHECK_EQ(hold_pin(&b, false, 140, 400), BUTTON_EV_NONE);    /* 40 ms of chatter: no press */
}

static void two_quick_presses(void)
{
  button_t b;
  button_init(&b);
  hold_pin(&b, false, 0, 100);
  hold_pin(&b, true, 100, 300);
  CHECK_EQ(hold_pin(&b, false, 300, 500), BUTTON_EV_SHORT);
  hold_pin(&b, true, 500, 700);
  CHECK_EQ(hold_pin(&b, false, 700, 900), BUTTON_EV_SHORT);
}

void test_button(void)
{
  RUN(short_press_is_next_room);
  RUN(long_hold_fires_once_while_held);
  RUN(bounce_is_ignored);
  RUN(two_quick_presses);
}
