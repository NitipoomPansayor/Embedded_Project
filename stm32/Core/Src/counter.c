#include "counter.h"
#include "app_config.h"

static void enter(counter_t *c, counter_state_t s, uint32_t now_ms)
{
  c->state = s;
  c->state_since_ms = now_ms;
  c->clear_timing = false;
}

void counter_init(counter_t *c, uint16_t count)
{
  c->capacity = 0;
  c->count = 0;
  counter_set(c, count);
  enter(c, COUNTER_IDLE, 0);
}

counter_event_t counter_update(counter_t *c, bool beam_blocked, bool us_blocked, uint32_t now_ms)
{
  switch (c->state)
  {
    case COUNTER_IDLE:
      if (beam_blocked && us_blocked)
      {
        /* Both at once: no way to tell the direction. Wait until the doorway is clear. */
        enter(c, COUNTER_WAIT_CLEAR, now_ms);
      }
      else if (beam_blocked)
      {
        enter(c, COUNTER_WAIT_US, now_ms);
      }
      else if (us_blocked)
      {
        enter(c, COUNTER_WAIT_BEAM, now_ms);
      }
      return COUNTER_EV_NONE;

    case COUNTER_WAIT_US:
      if (us_blocked)
      {
        if (c->count < COUNT_MAX)
        {
          c->count++;
        }
        enter(c, COUNTER_WAIT_CLEAR, now_ms);
        return COUNTER_EV_IN;
      }
      if ((now_ms - c->state_since_ms) >= DIR_TIMEOUT_MS)
      {
        enter(c, COUNTER_WAIT_CLEAR, now_ms);
        return COUNTER_EV_TIMEOUT;
      }
      return COUNTER_EV_NONE;

    case COUNTER_WAIT_BEAM:
      if (beam_blocked)
      {
        enter(c, COUNTER_WAIT_CLEAR, now_ms);
        if (c->count == 0)
        {
          return COUNTER_EV_OUT_AT_ZERO;
        }
        c->count--;
        return COUNTER_EV_OUT;
      }
      if ((now_ms - c->state_since_ms) >= DIR_TIMEOUT_MS)
      {
        enter(c, COUNTER_WAIT_CLEAR, now_ms);
        return COUNTER_EV_TIMEOUT;
      }
      return COUNTER_EV_NONE;

    case COUNTER_WAIT_CLEAR:
    default:
      if (beam_blocked || us_blocked)
      {
        c->clear_timing = false;
      }
      else if (!c->clear_timing)
      {
        c->clear_timing = true;
        c->clear_since_ms = now_ms;
      }
      else if ((now_ms - c->clear_since_ms) >= CLEAR_HOLD_MS)
      {
        enter(c, COUNTER_IDLE, now_ms);
      }
      return COUNTER_EV_NONE;
  }
}

void counter_set(counter_t *c, uint16_t count)
{
  c->count = (count > COUNT_MAX) ? (uint16_t)COUNT_MAX : count;
}

void counter_set_capacity(counter_t *c, uint16_t capacity)
{
  c->capacity = capacity;
}

uint16_t counter_count(const counter_t *c)
{
  return c->count;
}

bool counter_is_full(const counter_t *c)
{
  return c->capacity > 0 && c->count >= c->capacity;
}

const char *counter_state_name(counter_state_t s)
{
  switch (s)
  {
    case COUNTER_IDLE:       return "idle";
    case COUNTER_WAIT_US:    return "wait-us";
    case COUNTER_WAIT_BEAM:  return "wait-beam";
    case COUNTER_WAIT_CLEAR: return "wait-clear";
    default:                 return "?";
  }
}
