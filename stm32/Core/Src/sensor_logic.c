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

/* ---- Beam tracker ---- */

void beam_tracker_init(beam_tracker_t *t, uint16_t ambient, uint16_t lit, uint32_t now_ms)
{
  ema_init(&t->lit, lit, BEAM_LIT_EMA_SHIFT);
  t->ambient = ambient;
  debounce_init(&t->blocked, false);
  t->last_ambient_ms = now_ms;
  t->blocked_since_ms = now_ms;
  t->relearn_lit = false;
}

beam_action_t beam_tracker_sample(beam_tracker_t *t, uint16_t reading, uint32_t now_ms)
{
  bool aligned = beam_tracker_aligned(t);
  bool raw_blocked = aligned && beam_sample_blocked(reading, ema_value(&t->lit), t->ambient);
  bool was_blocked = t->blocked.state;
  bool now_blocked = debounce_update(&t->blocked, raw_blocked, BEAM_DEBOUNCE_SAMPLES);
  if (now_blocked && !was_blocked)
  {
    t->blocked_since_ms = now_ms;
  }
  /* Learn the lit level only from an unbroken beam. While misaligned, keep learning so it
     recovers once the laser is pointed at the LDR again. */
  if (!aligned || (!raw_blocked && !now_blocked))
  {
    ema_add(&t->lit, reading);
  }

  bool due = (now_ms - t->last_ambient_ms) >= BEAM_AMBIENT_PERIOD_MS;
  /* Normal room-light check: only on an unbroken beam, also not on the first blocked sample
     of a crossing (raw_blocked but not yet debounced), so it never cuts into a crossing. */
  if (due && !raw_blocked && !now_blocked)
  {
    return BEAM_ACTION_MEASURE_AMBIENT;
  }
  /* "Blocked" for longer than any crossing: most likely the room light changed and the unbroken
     beam now reads past the old midpoint. Without this the tracker would never learn again
     (it only learns from an unbroken beam) and stay blocked until reboot. Re-measure ambient
     and re-learn lit; if someone really stands in the beam, the gap comes out too small, the
     beam reports misaligned (ERR,BEAM, counting paused) and recovers once they step away. */
  if (due && now_blocked && (now_ms - t->blocked_since_ms) >= BEAM_STUCK_MS)
  {
    t->relearn_lit = true;
    return BEAM_ACTION_MEASURE_AMBIENT;
  }
  return BEAM_ACTION_NONE;
}

void beam_tracker_set_ambient(beam_tracker_t *t, uint16_t ambient, uint32_t now_ms)
{
  t->ambient = ambient;
  t->last_ambient_ms = now_ms;
}

bool beam_tracker_wants_lit_relearn(const beam_tracker_t *t)
{
  return t->relearn_lit;
}

void beam_tracker_seed_lit(beam_tracker_t *t, uint16_t lit)
{
  ema_init(&t->lit, lit, BEAM_LIT_EMA_SHIFT);
  debounce_init(&t->blocked, false);
  t->relearn_lit = false;
}

bool beam_tracker_blocked(const beam_tracker_t *t)
{
  return t->blocked.state;
}

bool beam_tracker_aligned(const beam_tracker_t *t)
{
  return beam_levels_ok(ema_value(&t->lit), t->ambient, BEAM_MIN_GAP);
}

uint16_t beam_tracker_lit(const beam_tracker_t *t)
{
  return ema_value(&t->lit);
}
