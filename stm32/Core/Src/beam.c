#include "beam.h"
#include "app_config.h"
#include "main.h"
#include "sensor_logic.h"

extern ADC_HandleTypeDef hadc1;

typedef enum
{
  PH_AMBIENT,  /* laser off, waiting BEAM_OFF_MS, then measure ambient */
  PH_SETTLE,   /* laser back on, waiting for the LDR to settle */
  PH_LIT_INIT, /* boot only: average the first lit level */
  PH_RUN       /* laser on, detecting */
} phase_t;

static phase_t phase;
static uint32_t phase_start_ms;
static uint32_t last_sample_ms;
static uint32_t last_ambient_ms;
static bool ready;
static uint16_t ambient;
static ema_t lit;
static uint32_t lit_init_sum;
static uint8_t lit_init_n;
static uint16_t last_raw;
static debounce_t blocked;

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
  debounce_init(&blocked, false);
  laser(false);
  enter(PH_AMBIENT, now_ms);
}

void beam_update(uint32_t now_ms)
{
  switch (phase)
  {
    case PH_AMBIENT:
      if ((now_ms - phase_start_ms) >= BEAM_OFF_MS)
      {
        ambient = adc_read_avg();
        last_ambient_ms = now_ms;
        laser(true);
        enter(PH_SETTLE, now_ms);
      }
      break;

    case PH_SETTLE:
      if ((now_ms - phase_start_ms) >= BEAM_SETTLE_MS)
      {
        if (ready)
        {
          enter(PH_RUN, now_ms);
        }
        else
        {
          lit_init_sum = 0;
          lit_init_n = 0;
          enter(PH_LIT_INIT, now_ms);
        }
        last_sample_ms = now_ms;
      }
      break;

    case PH_LIT_INIT:
      if ((now_ms - last_sample_ms) >= BEAM_SAMPLE_MS)
      {
        last_sample_ms = now_ms;
        last_raw = adc_read();
        lit_init_sum += last_raw;
        if (++lit_init_n >= BEAM_LIT_INIT_SAMPLES)
        {
          ema_init(&lit, (uint16_t)(lit_init_sum / lit_init_n), BEAM_LIT_EMA_SHIFT);
          ready = true;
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
      {
        bool aligned = beam_levels_ok(ema_value(&lit), ambient, BEAM_MIN_GAP);
        bool raw_blocked = aligned && beam_sample_blocked(last_raw, ema_value(&lit), ambient);
        bool now_blocked = debounce_update(&blocked, raw_blocked, BEAM_DEBOUNCE_SAMPLES);
        /* Learn the lit level only from an unbroken beam. While misaligned, keep learning so it
           recovers once the laser is pointed at the LDR again. */
        if (!aligned || (!raw_blocked && !now_blocked))
        {
          ema_add(&lit, last_raw);
        }
        /* Time to re-measure room light, but never in the middle of a crossing. */
        if (!now_blocked && (now_ms - last_ambient_ms) >= BEAM_AMBIENT_PERIOD_MS)
        {
          laser(false);
          enter(PH_AMBIENT, now_ms);
        }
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
  return blocked.state;
}

bool beam_misaligned(void)
{
  return ready && !beam_levels_ok(ema_value(&lit), ambient, BEAM_MIN_GAP);
}

uint16_t beam_last_raw(void)
{
  return last_raw;
}

uint16_t beam_lit(void)
{
  return ready ? ema_value(&lit) : 0;
}

uint16_t beam_ambient(void)
{
  return ambient;
}
