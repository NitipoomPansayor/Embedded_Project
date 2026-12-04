#include "unit.h"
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

void test_sensor_logic(void)
{
  RUN(beam_blocked_both_adc_directions);
  RUN(beam_alignment);
  RUN(debounce_needs_two_in_a_row);
  RUN(ema_follows_slowly);
  RUN(ultrasonic_echo_range);
  RUN(ultrasonic_blocked);
  RUN(ultrasonic_baseline);
}
