#include "ultrasonic.h"
#include "app_config.h"
#include "main.h"
#include "sensor_logic.h"

extern TIM_HandleTypeDef htim3;

/* ---- Echo capture (TIM3 CH1 interrupt) ----
   The channel listens for one edge at a time (rising, then falling), so the edge type comes
   from this state rather than from re-reading the pin, which a glitch could get wrong. */
static volatile uint32_t ic_rising;
static volatile uint32_t ic_width_us;
static volatile uint8_t ic_waiting_falling;
static volatile uint8_t ic_done;

void HAL_TIM_IC_CaptureCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance != TIM3 || htim->Channel != HAL_TIM_ACTIVE_CHANNEL_1)
  {
    return;
  }
  uint32_t capture = HAL_TIM_ReadCapturedValue(htim, TIM_CHANNEL_1); /* also clears the flag */
  if (ic_done)
  {
    /* This ping already has its echo and the main loop hasn't read it yet: ignore a second
       echo or a glitch so it can't overwrite the measurement. capture_rearm() clears ic_done
       before the next ping. */
    return;
  }
  if (!ic_waiting_falling)
  {
    ic_rising = capture;
    ic_waiting_falling = 1;
    __HAL_TIM_SET_CAPTUREPOLARITY(htim, TIM_CHANNEL_1, TIM_INPUTCHANNELPOLARITY_FALLING);
  }
  else
  {
    /* 16-bit timer: the uint16_t cast handles a counter wrap between the two edges. */
    ic_width_us = (uint16_t)(capture - ic_rising);
    ic_waiting_falling = 0;
    ic_done = 1;
    __HAL_TIM_SET_CAPTUREPOLARITY(htim, TIM_CHANNEL_1, TIM_INPUTCHANNELPOLARITY_RISING);
  }
}

/* Reset the capture state before each ping, so an echo left half-measured by a timeout can't
   leak into the next measurement. */
static void capture_rearm(void)
{
  HAL_NVIC_DisableIRQ(TIM3_IRQn);
  ic_waiting_falling = 0;
  ic_done = 0;
  __HAL_TIM_SET_CAPTUREPOLARITY(&htim3, TIM_CHANNEL_1, TIM_INPUTCHANNELPOLARITY_RISING);
  __HAL_TIM_CLEAR_FLAG(&htim3, TIM_FLAG_CC1 | TIM_FLAG_CC1OF);
  HAL_NVIC_EnableIRQ(TIM3_IRQn);
}

/* ---- 10 µs trigger pulse: HAL_GetTick() is only 1 ms, so use the DWT cycle counter ---- */
static void dwt_init(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

static void delay_us(uint32_t us)
{
  uint32_t start = DWT->CYCCNT;
  uint32_t ticks = us * (HAL_RCC_GetHCLKFreq() / 1000000u);
  while ((DWT->CYCCNT - start) < ticks)
  {
  }
}

/* ---- Ping state machine ---- */
static bool pinging;
static uint32_t ping_start_ms;
static uint32_t last_ping_ms;
static int32_t last_cm;

static bool ready;
static bool error;
static uint16_t baseline_cm;
static us_baseline_t baseline;
static uint32_t baseline_retry_ms;
static debounce_t blocked;
static bool capture_started;

static void start_capture(uint32_t now_ms)
{
  capture_started = HAL_TIM_IC_Start_IT(&htim3, TIM_CHANNEL_1) == HAL_OK;
  if (!capture_started)
  {
    error = true; /* reported as ERR,US; retried with the baseline */
    baseline_retry_ms = now_ms;
  }
}

void us_init(uint32_t now_ms)
{
  dwt_init();
  ready = false;
  error = false;
  pinging = false;
  last_cm = US_NO_ECHO;
  last_ping_ms = now_ms - US_PING_PERIOD_MS; /* ping right away */
  us_baseline_reset(&baseline);
  debounce_init(&blocked, false);
  baseline_retry_ms = now_ms;
  start_capture(now_ms);
}

static void handle_distance(int32_t cm, uint32_t now_ms)
{
  last_cm = cm;
  if (ready)
  {
    debounce_update(&blocked, us_sample_blocked(cm, baseline_cm, US_BLOCK_MARGIN_CM), US_DEBOUNCE_PINGS);
    return;
  }
  if (error && (now_ms - baseline_retry_ms) < US_BASELINE_RETRY_MS)
  {
    return; /* waiting to retry the baseline */
  }
  if (!capture_started)
  {
    start_capture(now_ms); /* the timer failed to start at boot: try again */
    return;
  }
  us_baseline_add(&baseline, cm);
  if (baseline.total >= US_BASELINE_PINGS)
  {
    if (us_baseline_result(&baseline, US_BASELINE_MIN_VALID, &baseline_cm))
    {
      ready = true;
      error = false;
    }
    else
    {
      error = true;
      baseline_retry_ms = now_ms;
    }
    us_baseline_reset(&baseline);
  }
}

void us_update(uint32_t now_ms)
{
  if (!pinging)
  {
    if ((now_ms - last_ping_ms) >= US_PING_PERIOD_MS)
    {
      last_ping_ms = now_ms;
      ping_start_ms = now_ms;
      capture_rearm();
      HAL_GPIO_WritePin(US_TRIG_GPIO_Port, US_TRIG_Pin, GPIO_PIN_SET);
      delay_us(US_TRIG_PULSE_US);
      HAL_GPIO_WritePin(US_TRIG_GPIO_Port, US_TRIG_Pin, GPIO_PIN_RESET);
      pinging = true;
    }
    return;
  }
  if (ic_done)
  {
    pinging = false;
    handle_distance(us_echo_to_cm(ic_width_us), now_ms);
  }
  else if ((now_ms - ping_start_ms) > US_ECHO_TIMEOUT_MS)
  {
    pinging = false;
    handle_distance(US_NO_ECHO, now_ms);
  }
}

bool us_ready(void)
{
  return ready;
}

bool us_error(void)
{
  return error;
}

bool us_blocked(void)
{
  return blocked.state;
}

int32_t us_last_cm(void)
{
  return last_cm;
}

uint16_t us_baseline_cm(void)
{
  return baseline_cm;
}
