#include "unit.h"
#include "app_config.h"
#include "counter.h"

/* Drive the state machine with (beam, us) held from `from` up to (not incl.) `to`, in 10 ms
   steps like the main loop. Returns the last non-NONE event. */
static counter_event_t hold(counter_t *c, int beam, int us, uint32_t from, uint32_t to)
{
  counter_event_t last = COUNTER_EV_NONE;
  for (uint32_t t = from; t < to; t += 10)
  {
    counter_event_t ev = counter_update(c, beam, us, t);
    if (ev != COUNTER_EV_NONE) last = ev;
  }
  return last;
}

static void walk_in_counts_up(void)
{
  counter_t c;
  counter_init(&c, 0);
  CHECK_EQ(hold(&c, 1, 0, 0, 300), COUNTER_EV_NONE);      /* corridor-side beam first */
  CHECK_EQ(c.state, COUNTER_WAIT_US);
  CHECK_EQ(hold(&c, 1, 1, 300, 400), COUNTER_EV_IN);      /* then the room-side ultrasonic */
  CHECK_EQ(counter_count(&c), 1);
  CHECK_EQ(hold(&c, 0, 1, 400, 600), COUNTER_EV_NONE);    /* still in the doorway: no double count */
  CHECK_EQ(counter_count(&c), 1);
  hold(&c, 0, 0, 600, 900);
  CHECK_EQ(c.state, COUNTER_IDLE);
}

static void walk_out_counts_down(void)
{
  counter_t c;
  counter_init(&c, 3);
  hold(&c, 0, 1, 0, 200);
  CHECK_EQ(c.state, COUNTER_WAIT_BEAM);
  CHECK_EQ(hold(&c, 1, 1, 200, 300), COUNTER_EV_OUT);
  CHECK_EQ(counter_count(&c), 2);
}

static void out_at_zero_stays_zero(void)
{
  counter_t c;
  counter_init(&c, 0);
  hold(&c, 0, 1, 0, 200);
  CHECK_EQ(hold(&c, 1, 0, 200, 300), COUNTER_EV_OUT_AT_ZERO);
  CHECK_EQ(counter_count(&c), 0);
}

static void peek_into_beam_and_back_out_is_ignored(void)
{
  counter_t c;
  counter_init(&c, 2);
  hold(&c, 1, 0, 0, 400);                                         /* steps into the laser */
  CHECK_EQ(hold(&c, 0, 0, 400, DIR_TIMEOUT_MS + 10), COUNTER_EV_TIMEOUT); /* backs out */
  CHECK_EQ(counter_count(&c), 2);
  hold(&c, 0, 0, DIR_TIMEOUT_MS + 10, DIR_TIMEOUT_MS + 300);
  CHECK_EQ(c.state, COUNTER_IDLE);
}

static void timeout_from_room_side_is_ignored(void)
{
  counter_t c;
  counter_init(&c, 2);
  CHECK_EQ(hold(&c, 0, 1, 0, DIR_TIMEOUT_MS + 10), COUNTER_EV_TIMEOUT);
  CHECK_EQ(counter_count(&c), 2);
}

static void just_before_timeout_still_counts(void)
{
  counter_t c;
  counter_init(&c, 0);
  hold(&c, 1, 0, 0, DIR_TIMEOUT_MS - 10);  /* last step at 1480 ms */
  CHECK_EQ(counter_update(&c, 1, 1, DIR_TIMEOUT_MS - 10), COUNTER_EV_IN);
  CHECK_EQ(counter_count(&c), 1);
}

static void clear_hold_needs_200ms_of_both_clear(void)
{
  counter_t c;
  counter_init(&c, 0);
  hold(&c, 1, 0, 0, 100);
  hold(&c, 1, 1, 100, 200);                 /* IN */
  hold(&c, 0, 0, 200, 300);                 /* 100 ms clear ... */
  hold(&c, 0, 1, 300, 320);                 /* ... a flicker resets the hold */
  hold(&c, 0, 0, 320, 500);                 /* 180 ms clear: not yet */
  CHECK_EQ(c.state, COUNTER_WAIT_CLEAR);
  hold(&c, 0, 0, 500, 540);
  CHECK_EQ(c.state, COUNTER_IDLE);
}

static void both_at_once_is_not_counted(void)
{
  counter_t c;
  counter_init(&c, 1);
  CHECK_EQ(hold(&c, 1, 1, 0, 300), COUNTER_EV_NONE);
  CHECK_EQ(counter_count(&c), 1);
  CHECK_EQ(c.state, COUNTER_WAIT_CLEAR);
}

static void two_people_in_a_row(void)
{
  counter_t c;
  counter_init(&c, 0);
  uint32_t t = 0;
  for (int i = 0; i < 2; i++)
  {
    hold(&c, 1, 0, t, t + 150);
    hold(&c, 1, 1, t + 150, t + 250);
    hold(&c, 0, 1, t + 250, t + 400);
    hold(&c, 0, 0, t + 400, t + 650);
    t += 650;
  }
  CHECK_EQ(counter_count(&c), 2);
}

static void tick_wraparound_is_safe(void)
{
  counter_t c;
  counter_init(&c, 0);
  uint32_t start = 0xFFFFFF00u; /* HAL_GetTick wraps after ~49 days */
  counter_update(&c, 1, 0, start);
  CHECK_EQ(counter_update(&c, 1, 0, start + 200u), COUNTER_EV_NONE); /* wrapped, only 200 ms later */
  CHECK_EQ(counter_update(&c, 1, 1, start + 300u), COUNTER_EV_IN);
}

static void set_reset_and_full(void)
{
  counter_t c;
  counter_init(&c, 0);
  CHECK(!counter_is_full(&c));               /* no capacity set */
  counter_set(&c, 5);
  CHECK(!counter_is_full(&c));
  counter_set_capacity(&c, 3);
  CHECK(counter_is_full(&c));                /* above capacity */
  counter_set(&c, 3);
  CHECK(counter_is_full(&c));                /* at capacity */
  counter_set(&c, 2);
  CHECK(!counter_is_full(&c));
  counter_set(&c, 0);
  CHECK_EQ(counter_count(&c), 0);
  counter_set(&c, 60000);
  CHECK_EQ(counter_count(&c), COUNT_MAX);    /* clamped */
}

void test_counter(void)
{
  RUN(walk_in_counts_up);
  RUN(walk_out_counts_down);
  RUN(out_at_zero_stays_zero);
  RUN(peek_into_beam_and_back_out_is_ignored);
  RUN(timeout_from_room_side_is_ignored);
  RUN(just_before_timeout_still_counts);
  RUN(clear_hold_needs_200ms_of_both_clear);
  RUN(both_at_once_is_not_counted);
  RUN(two_people_in_a_row);
  RUN(tick_wraparound_is_safe);
  RUN(set_reset_and_full);
}
