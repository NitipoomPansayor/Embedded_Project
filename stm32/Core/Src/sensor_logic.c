#include "sensor_logic.h"
#include "app_config.h"

static uint16_t absdiff(uint16_t a, uint16_t b)
{
  return (a > b) ? (uint16_t)(a - b) : (uint16_t)(b - a);
}

void debounce_init(debounce_t *d, bool state)
{
  d->state = state;
  d->streak = 0;
}

bool debounce_update(debounce_t *d, bool raw, uint8_t need)
{
  if (raw == d->state)
  {
    d->streak = 0;
  }
  else if (++d->streak >= need)
  {
    d->state = raw;
    d->streak = 0;
  }
  return d->state;
}

bool beam_sample_blocked(uint16_t reading, uint16_t lit, uint16_t ambient)
{
  return absdiff(reading, ambient) < absdiff(reading, lit);
}

bool beam_levels_ok(uint16_t lit, uint16_t ambient, uint16_t min_gap)
{
  return absdiff(lit, ambient) >= min_gap;
}

void ema_init(ema_t *e, uint16_t value, uint8_t shift)
{
  e->shift = shift;
  e->acc = (uint32_t)value << shift;
}

void ema_add(ema_t *e, uint16_t sample)
{
  /* acc += sample - acc / 2^shift, done without going negative. */
  e->acc = e->acc - (e->acc >> e->shift) + sample;
}

uint16_t ema_value(const ema_t *e)
{
  return (uint16_t)(e->acc >> e->shift);
}

int32_t us_echo_to_cm(uint32_t pulse_us)
{
  /* The TIM3 input filter only rejects spikes up to ~3 µs; a longer one still looks like an
     echo and would read as a person right in front of the sensor. */
  if (pulse_us < US_ECHO_MIN_US || pulse_us > US_ECHO_MAX_US)
  {
    return US_NO_ECHO;
  }
  return (int32_t)(pulse_us / 58u);
}

bool us_sample_blocked(int32_t distance_cm, uint16_t baseline_cm, uint16_t margin_cm)
{
  if (distance_cm < 0)
  {
    return false;
  }
  return (distance_cm + (int32_t)margin_cm) < (int32_t)baseline_cm;
}

void us_baseline_reset(us_baseline_t *b)
{
  b->sum_cm = 0;
  b->valid = 0;
  b->total = 0;
}

void us_baseline_add(us_baseline_t *b, int32_t distance_cm)
{
  b->total++;
  if (distance_cm >= 0)
  {
    b->sum_cm += (uint32_t)distance_cm;
    b->valid++;
  }
}

bool us_baseline_result(const us_baseline_t *b, uint8_t min_valid, uint16_t *baseline_cm)
{
  if (b->valid == 0 || b->valid < min_valid)
  {
    return false;
  }
  *baseline_cm = (uint16_t)(b->sum_cm / b->valid);
  return true;
}
