#include "unit.h"
#include "app_config.h"
#include "sensor_logic.h"

static void beam_blocked_both_adc_directions(void)
{
  /* More light = higher reading: lit 3000, ambient 1000, midpoint 2000 */
  CHECK(!beam_sample_blocked(2900, 3000, 1000));
  CHECK(!beam_sample_blocked(2100, 3000, 1000));
  CHECK(beam_sample_blocked(1900, 3000, 1000));
  CHECK(beam_sample_blocked(1000, 3000, 1000));
  /* More light = lower reading (LDR wired the other way): lit 500, ambient 2500 */
  CHECK(!beam_sample_blocked(600, 500, 2500));
  CHECK(beam_sample_blocked(1600, 500, 2500));
  CHECK(beam_sample_blocked(2600, 500, 2500));
}

static void beam_alignment(void)
{
  CHECK(beam_levels_ok(3000, 1000, 200));
  CHECK(beam_levels_ok(500, 2500, 200));
  CHECK(!beam_levels_ok(1100, 1000, 200));  /* laser misses the LDR */
  CHECK(beam_levels_ok(1200, 1000, 200));   /* exactly the minimum gap */
}

static void debounce_needs_two_in_a_row(void)
{
  debounce_t d;
  debounce_init(&d, false);
  CHECK(!debounce_update(&d, true, 2));   /* one blocked sample: not yet */
  CHECK(!debounce_update(&d, false, 2));  /* glitch over, streak resets */
  CHECK(!debounce_update(&d, true, 2));
  CHECK(debounce_update(&d, true, 2));    /* two in a row */
  CHECK(debounce_update(&d, false, 2));   /* clearing is debounced too */
  CHECK(!debounce_update(&d, false, 2));
}

static void ema_follows_slowly(void)
{
  ema_t e;
  ema_init(&e, 1000, 4);
  CHECK_EQ(ema_value(&e), 1000);
  for (int i = 0; i < 200; i++) ema_add(&e, 2000);
  CHECK(ema_value(&e) >= 1995 && ema_value(&e) <= 2000);  /* converges */
  ema_init(&e, 1000, 4);
  ema_add(&e, 2000);
  CHECK_EQ(ema_value(&e), 1062);  /* one sample moves it 1/16 of the way */
  ema_init(&e, 4095, 4);
  for (int i = 0; i < 300; i++) ema_add(&e, 0);
  CHECK(ema_value(&e) <= 15);     /* and down again, no underflow */
}

static void ultrasonic_echo_range(void)
{
  CHECK_EQ(us_echo_to_cm(5800), 100);
  CHECK_EQ(us_echo_to_cm(116), 2);            /* HC-SR04 minimum, 2 cm */
  CHECK_EQ(us_echo_to_cm(23200), 400);        /* maximum, 400 cm */
  CHECK_EQ(us_echo_to_cm(115), US_NO_ECHO);   /* a short spike the input filter let through */
  CHECK_EQ(us_echo_to_cm(0), US_NO_ECHO);     /* would otherwise read as 0 cm = blocked */
  CHECK_EQ(us_echo_to_cm(23201), US_NO_ECHO);
  CHECK_EQ(us_echo_to_cm(65535), US_NO_ECHO);
  CHECK(!us_sample_blocked(us_echo_to_cm(40), 100, 15)); /* the glitch never counts as a person */
}

static void ultrasonic_blocked(void)
{
  CHECK(!us_sample_blocked(US_NO_ECHO, 100, 15));  /* no echo = clear */
  CHECK(!us_sample_blocked(95, 100, 15));          /* noise near the baseline */
  CHECK(!us_sample_blocked(85, 100, 15));          /* exactly the margin: not yet */
  CHECK(us_sample_blocked(84, 100, 15));
  CHECK(us_sample_blocked(30, 100, 15));
  CHECK(!us_sample_blocked(5, 10, 15));            /* baseline shorter than the margin */
}

static void ultrasonic_baseline(void)
{
  us_baseline_t b;
  uint16_t base = 0;
  us_baseline_reset(&b);
  for (int i = 0; i < 10; i++) us_baseline_add(&b, i < 8 ? 100 + i : US_NO_ECHO);
  CHECK(us_baseline_result(&b, 5, &base));
  CHECK_EQ(base, 103);  /* average of 100..107 */
  us_baseline_reset(&b);
  for (int i = 0; i < 10; i++) us_baseline_add(&b, i < 4 ? 100 : US_NO_ECHO);
  CHECK(!us_baseline_result(&b, 5, &base));  /* only 4 echoes */
  us_baseline_reset(&b);
  CHECK(!us_baseline_result(&b, 0, &base));  /* nothing at all */
}

/* ---- Beam tracker ---- */

/* Feeds `reading` every 10 ms from `from` up to (not incl.) `to`. Returns the time of the first
   MEASURE_AMBIENT request, or 0 if there was none. */
static uint32_t feed_beam(beam_tracker_t *t, uint16_t reading, uint32_t from, uint32_t to)
{
  for (uint32_t ms = from; ms < to; ms += 10)
  {
    if (beam_tracker_sample(t, reading, ms) == BEAM_ACTION_MEASURE_AMBIENT) return ms;
  }
  return 0;
}

static void beam_tracker_periodic_ambient(void)
{
  beam_tracker_t t;
  beam_tracker_init(&t, 1000, 3000, 0);
  CHECK_EQ(feed_beam(&t, 3000, 10, 5000), BEAM_AMBIENT_PERIOD_MS);  /* room light every 2 s */
  beam_tracker_set_ambient(&t, 1000, 2100);
  CHECK(!beam_tracker_wants_lit_relearn(&t));
  CHECK_EQ(feed_beam(&t, 3000, 2110, 9000), 2100 + BEAM_AMBIENT_PERIOD_MS);
}

static void beam_tracker_normal_crossing(void)
{
  beam_tracker_t t;
  beam_tracker_init(&t, 1000, 3000, 0);
  feed_beam(&t, 3000, 10, 500);
  CHECK_EQ(feed_beam(&t, 1050, 500, 1200), 0);   /* 0.7 s in the beam: no laser-off window */
  CHECK(beam_tracker_blocked(&t));
  CHECK_EQ(beam_tracker_lit(&t), 3000);          /* the blocked level is not learned as lit */
  feed_beam(&t, 3000, 1200, 1300);
  CHECK(!beam_tracker_blocked(&t));
}

/* Review #3: a crossing that starts right when the 2 s timer is due must not turn the laser off. */
static void beam_tracker_no_ambient_on_first_blocked_sample(void)
{
  beam_tracker_t t;
  beam_tracker_init(&t, 1000, 3000, 0);
  CHECK_EQ(feed_beam(&t, 3000, 10, BEAM_AMBIENT_PERIOD_MS), 0);   /* last unbroken at 1990 ms */
  /* First blocked sample exactly when due: not debounced yet, but already raw-blocked. */
  CHECK_EQ(beam_tracker_sample(&t, 1050, BEAM_AMBIENT_PERIOD_MS), BEAM_ACTION_NONE);
  CHECK_EQ(beam_tracker_sample(&t, 1050, BEAM_AMBIENT_PERIOD_MS + 10), BEAM_ACTION_NONE);
  CHECK(beam_tracker_blocked(&t));
}

/* Review #1: room lights switched off. The unbroken beam now reads past the old midpoint, so the
   tracker sees "blocked" forever unless it re-measures and re-learns. */
static void beam_tracker_recovers_after_lights_off(void)
{
  beam_tracker_t t;
  beam_tracker_init(&t, 1000, 3000, 0);          /* lights on: midpoint 2000 */
  feed_beam(&t, 3000, 10, 1000);
  uint32_t asked = feed_beam(&t, 1800, 1000, 20000);  /* lights off: unbroken beam reads 1800 */
  CHECK(asked >= 1000 + BEAM_STUCK_MS);          /* not during a normal crossing ... */
  CHECK(asked != 0 && asked <= 1000 + BEAM_STUCK_MS + BEAM_AMBIENT_PERIOD_MS); /* ... but soon after */
  if (asked == 0) return;
  beam_tracker_set_ambient(&t, 300, asked + 100);     /* laser off: dark room */
  CHECK(beam_tracker_wants_lit_relearn(&t));
  beam_tracker_seed_lit(&t, 1800);                    /* laser on: new lit level */
  CHECK(!beam_tracker_blocked(&t));
  CHECK(beam_tracker_aligned(&t));
  feed_beam(&t, 1800, asked + 200, asked + 400);
  CHECK(!beam_tracker_blocked(&t));
  feed_beam(&t, 320, asked + 400, asked + 500);       /* a real person still blocks it */
  CHECK(beam_tracker_blocked(&t));
}

/* Someone stands in the beam longer than BEAM_STUCK_MS: the re-learn sees no gap (misaligned,
   counting pauses), then recovers by itself once they step away. */
static void beam_tracker_person_standing_in_beam(void)
{
  beam_tracker_t t;
  beam_tracker_init(&t, 1000, 3000, 0);
  feed_beam(&t, 3000, 10, 500);
  uint32_t asked = feed_beam(&t, 1050, 500, 20000);
  CHECK(asked != 0);
  if (asked == 0) return;
  beam_tracker_set_ambient(&t, 1000, asked + 100);
  beam_tracker_seed_lit(&t, 1050);                    /* still blocked while re-learning */
  CHECK(!beam_tracker_aligned(&t));                   /* -> ERR,BEAM, counting paused */
  uint32_t ms = asked + 200;
  feed_beam(&t, 1050, ms, ms + 1000);
  CHECK(!beam_tracker_aligned(&t));
  ms += 1000;
  uint32_t back = 0;
  for (uint32_t at = ms; at < ms + 2000 && !back; at += 10)  /* they step away */
  {
    beam_tracker_sample(&t, 3000, at);
    if (beam_tracker_aligned(&t)) back = at;
  }
  CHECK(back != 0 && back - ms <= 500);               /* trusted again within half a second */
  feed_beam(&t, 3000, back, back + 400);
  CHECK(!beam_tracker_blocked(&t));
}

/* ---- Always-on laser (BEAM_LASER_SWITCHED 0) ----
   Numbers from the real board: ~70 with the laser on the LDR, ~1350 with the beam broken. */

static void always_on_never_turns_laser_off(void)
{
  beam_tracker_t t;
  beam_tracker_init_always_on(&t, 70, 0);
  CHECK_EQ(feed_beam(&t, 72, 10, 10000), 0);        /* no ambient window, ever */
  CHECK(beam_tracker_aligned(&t));
  CHECK(!beam_tracker_blocked(&t));
}

static void always_on_detects_a_crossing(void)
{
  beam_tracker_t t;
  beam_tracker_init_always_on(&t, 70, 0);
  feed_beam(&t, 72, 10, 500);
  beam_tracker_sample(&t, 1350, 500);
  CHECK(!beam_tracker_blocked(&t));                  /* one sample is not enough */
  beam_tracker_sample(&t, 1340, 510);
  CHECK(beam_tracker_blocked(&t));
  CHECK_EQ(beam_tracker_lit(&t), 72);                /* the shadow is not learned as lit */
  CHECK(beam_tracker_dark(&t) >= 1300);              /* shown as "amb" in the trace */
  feed_beam(&t, 1350, 520, 1100);
  feed_beam(&t, 71, 1100, 1200);
  CHECK(!beam_tracker_blocked(&t));
}

static void always_on_other_adc_direction(void)
{
  beam_tracker_t t;
  beam_tracker_init_always_on(&t, 3000, 0);          /* LDR wired the other way */
  feed_beam(&t, 900, 10, 100);
  CHECK(beam_tracker_blocked(&t));
}

static void always_on_ignores_small_changes(void)
{
  beam_tracker_t t;
  beam_tracker_init_always_on(&t, 70, 0);
  CHECK_EQ(feed_beam(&t, 70 + BEAM_BLOCK_DELTA - 50, 10, 3000), 0);
  CHECK(!beam_tracker_blocked(&t));                  /* room light shifted the reading a bit */
  CHECK(beam_tracker_lit(&t) > 70 + 100);            /* and the lit level followed it */
}

/* A lasting jump (room lights changed) is re-learned as the new lit level after BEAM_STUCK_MS. */
static void always_on_relearns_after_lights_change(void)
{
  beam_tracker_t t;
  beam_tracker_init_always_on(&t, 70, 0);
  feed_beam(&t, 70, 10, 1000);
  feed_beam(&t, 600, 1000, 1000 + BEAM_STUCK_MS - 100);
  CHECK(beam_tracker_blocked(&t));                   /* looks like a crossing at first */
  feed_beam(&t, 600, 1000 + BEAM_STUCK_MS - 100, 1000 + BEAM_STUCK_MS + 100);
  CHECK(!beam_tracker_blocked(&t));                  /* then accepted as the new normal */
  CHECK_EQ(beam_tracker_lit(&t), 600);
  feed_beam(&t, 1400, 6000, 6100);                   /* a person still blocks it */
  CHECK(beam_tracker_blocked(&t));
}

/* Someone stands in the beam > BEAM_STUCK_MS: re-learned, but restored at once when they leave,
   so the moment they step away is not another 4 s false "blocked". */
static void always_on_person_standing_then_leaving(void)
{
  beam_tracker_t t;
  beam_tracker_init_always_on(&t, 70, 0);
  feed_beam(&t, 70, 10, 500);
  feed_beam(&t, 1350, 500, 500 + BEAM_STUCK_MS + 200);
  CHECK(!beam_tracker_blocked(&t));                  /* re-learned while they stand there */
  beam_tracker_sample(&t, 72, 5000);                 /* they step away */
  CHECK(!beam_tracker_blocked(&t));
  CHECK_EQ(beam_tracker_lit(&t), 70);                /* old lit level restored */
  feed_beam(&t, 72, 5010, 5500);
  CHECK(!beam_tracker_blocked(&t));
  feed_beam(&t, 1350, 5500, 5600);                   /* next person detected normally */
  CHECK(beam_tracker_blocked(&t));
}

void test_sensor_logic(void)
{
  RUN(always_on_never_turns_laser_off);
  RUN(always_on_detects_a_crossing);
  RUN(always_on_other_adc_direction);
  RUN(always_on_ignores_small_changes);
  RUN(always_on_relearns_after_lights_change);
  RUN(always_on_person_standing_then_leaving);
  RUN(beam_tracker_periodic_ambient);
  RUN(beam_tracker_normal_crossing);
  RUN(beam_tracker_no_ambient_on_first_blocked_sample);
  RUN(beam_tracker_recovers_after_lights_off);
  RUN(beam_tracker_person_standing_in_beam);
  RUN(beam_blocked_both_adc_directions);
  RUN(beam_alignment);
  RUN(debounce_needs_two_in_a_row);
  RUN(ema_follows_slowly);
  RUN(ultrasonic_echo_range);
  RUN(ultrasonic_blocked);
  RUN(ultrasonic_baseline);
}
