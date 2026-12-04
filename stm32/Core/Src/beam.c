#include "beam.h"
#include "app_config.h"
#include "main.h"
#include "sensor_logic.h"

/* Hardware side of the beam: laser, ADC and the timing of the laser-off window.
   The decisions (blocked, misaligned, when to re-measure) are in sensor_logic.c's beam tracker,
   which is unit-tested on the PC. */

extern ADC_HandleTypeDef hadc1;

typedef enum
{
  PH_AMBIENT,  /* laser off, waiting BEAM_OFF_MS, then measure ambient */
  PH_SETTLE,   /* laser back on, waiting for the LDR to settle */
  PH_LIT_LEARN,/* boot, or after a stuck "blocked": average a fresh lit level */
  PH_RUN       /* laser on, detecting */
} phase_t;

static phase_t phase;
static uint32_t phase_start_ms;
static uint32_t last_sample_ms;
static bool ready;
static uint16_t boot_ambient;
static beam_tracker_t tracker;
static uint32_t lit_learn_sum;
static uint8_t lit_learn_n;
static uint16_t last_raw;

static void laser(bool on)
{
  HAL_GPIO_WritePin(LASER_EN_GPIO_Port, LASER_EN_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static uint16_t adc_read(void)
{
  uint16_t value = last_raw; /* on a failed conversion keep the previous value */
  if (HAL_ADC_Start(&hadc1) == HAL_OK)
  {
    if (HAL_ADC_PollForConversion(&hadc1, 2) == HAL_OK)
    {
      value = (uint16_t)HAL_ADC_GetValue(&hadc1);
    }
    (void)HAL_ADC_Stop(&hadc1);
  }
  return value;
}

static uint16_t adc_read_avg(void)
{
  uint32_t sum = 0;
  for (uint8_t i = 0; i < BEAM_AVG_SAMPLES; i++)
  {
    sum += adc_read();
  }
  return (uint16_t)(sum / BEAM_AVG_SAMPLES);
}

static void enter(phase_t p, uint32_t now_ms)
{
  phase = p;
  phase_start_ms = now_ms;
}

void beam_init(uint32_t now_ms)
{
  ready = false;
  last_raw = 0;
  boot_ambient = 0;
#if BEAM_LASER_SWITCHED
  laser(false);
  enter(PH_AMBIENT, now_ms);
#else
  /* Laser wired to 5 V: it is already on and can't be switched off, so there is no ambient
     measurement. Go straight to learning the lit level. */
  laser(true);
  enter(PH_SETTLE, now_ms);
#endif
}

void beam_update(uint32_t now_ms)
{
  switch (phase)
  {
    case PH_AMBIENT:
      if ((now_ms - phase_start_ms) >= BEAM_OFF_MS)
      {
        uint16_t ambient = adc_read_avg();
        if (ready)
        {
          beam_tracker_set_ambient(&tracker, ambient, now_ms);
        }
        else
        {
          boot_ambient = ambient;
        }
        laser(true);
        enter(PH_SETTLE, now_ms);
      }
      break;

    case PH_SETTLE:
      if ((now_ms - phase_start_ms) >= BEAM_SETTLE_MS)
      {
        if (!ready || beam_tracker_wants_lit_relearn(&tracker))
        {
          lit_learn_sum = 0;
          lit_learn_n = 0;
          enter(PH_LIT_LEARN, now_ms);
        }
        else
        {
          enter(PH_RUN, now_ms);
        }
        last_sample_ms = now_ms;
      }
      break;

    case PH_LIT_LEARN:
      if ((now_ms - last_sample_ms) >= BEAM_SAMPLE_MS)
      {
        last_sample_ms = now_ms;
        last_raw = adc_read();
        lit_learn_sum += last_raw;
        if (++lit_learn_n >= BEAM_LIT_INIT_SAMPLES)
        {
          uint16_t lit = (uint16_t)(lit_learn_sum / lit_learn_n);
          if (ready)
          {
            beam_tracker_seed_lit(&tracker, lit);
          }
          else
          {
#if BEAM_LASER_SWITCHED
            beam_tracker_init(&tracker, boot_ambient, lit, now_ms);
#else
            beam_tracker_init_always_on(&tracker, lit, now_ms);
#endif
            ready = true;
          }
          enter(PH_RUN, now_ms);
        }
      }
      break;

    case PH_RUN:
    default:
      if ((now_ms - last_sample_ms) < BEAM_SAMPLE_MS)
      {
        break;
      }
      last_sample_ms = now_ms;
      last_raw = adc_read();
      if (beam_tracker_sample(&tracker, last_raw, now_ms) == BEAM_ACTION_MEASURE_AMBIENT)
      {
        /* Detection holds its last state while the laser is off. */
        laser(false);
        enter(PH_AMBIENT, now_ms);
      }
      break;
  }
}

bool beam_ready(void)
{
  return ready;
}

bool beam_blocked(void)
{
  return ready && beam_tracker_blocked(&tracker);
}

bool beam_misaligned(void)
{
  return ready && !beam_tracker_aligned(&tracker);
}

uint16_t beam_last_raw(void)
{
  return last_raw;
}

uint16_t beam_lit(void)
{
  return ready ? beam_tracker_lit(&tracker) : 0;
}

uint16_t beam_ambient(void)
{
#if BEAM_LASER_SWITCHED
  return ready ? tracker.ambient : boot_ambient;
#else
  /* No laser-off reading exists: show the last reading while blocked (0 until the first one),
     which is what a "beam broken" reading looks like on this board. */
  return ready ? beam_tracker_dark(&tracker) : 0;
#endif
}
