#include "app_main.h"
#include "app_config.h"
#include "beam.h"
#include "counter.h"
#include "debug_log.h"
#include "link.h"
#include "link_uart.h"
#include "main.h"
#include "ultrasonic.h"

/* People counting gate: scheduling and glue (docs/system_architecture.md section 4).
   Everything runs from app_loop() on HAL_GetTick() timestamps; nothing blocks for long. */

typedef enum
{
  APP_CALIBRATING,   /* boot: measuring the beam levels and the ultrasonic baseline */
  APP_WAIT_RESTORE,  /* boot: sending HELLO, waiting up to HELLO_WINDOW_MS for SET */
  APP_RUNNING
} app_phase_t;

static app_phase_t phase;
static counter_t counter;
static link_rx_t link_rx;

static uint32_t phase_start_ms;
static uint32_t last_hello_ms;
static uint32_t last_heartbeat_ms;
static uint32_t last_trace_ms;

static bool err_beam_active;
static bool err_us_active;
static uint32_t err_beam_ms;
static uint32_t err_us_ms;

static bool button_stable_pressed;
static bool button_raw_last;
static uint32_t button_change_ms;

/* A SET arrived before HELLO was even sent (e.g. during calibration): no need to wait for one. */
static bool count_restored;

static uint32_t last_link_check_ms;
static uint32_t reported_rx_dropped;
static uint32_t reported_rx_errors;

/* ---- ESP32 link ---- */

static void send_cnt(link_reason_t reason)
{
  char line[LINK_MAX_LINE + 2u];
  size_t len = link_fmt_cnt(line, sizeof line, counter_count(&counter), reason);
  link_uart_send(line, len);
}

static void send_hello(void)
{
  char line[LINK_MAX_LINE + 2u];
  link_uart_send(line, link_fmt_hello(line, sizeof line));
}

static void send_err(link_err_t code)
{
  char line[LINK_MAX_LINE + 2u];
  link_uart_send(line, link_fmt_err(line, sizeof line, code));
}

static void handle_message(const link_msg_t *msg)
{
  switch (msg->type)
  {
    case LINK_MSG_SET:
      counter_set(&counter, msg->value);
      send_cnt(LINK_REASON_SET);
      if (phase != APP_RUNNING)
      {
        debug_log("count restored to %u", counter_count(&counter));
        count_restored = true;
      }
      if (phase == APP_WAIT_RESTORE)
      {
        phase = APP_RUNNING;
        last_heartbeat_ms = HAL_GetTick();
      }
      break;
    case LINK_MSG_CAP:
      counter_set_capacity(&counter, msg->value);
      debug_log("capacity %u", msg->value);
      break;
    case LINK_MSG_GET:
      /* Before RUNNING the count may still be the boot 0, waiting for a restore: answering
         would let the ESP32 overwrite the real count in Firebase. The ESP32 gets our HELLO
         instead and restores us. */
      if (phase == APP_RUNNING)
      {
        send_cnt(LINK_REASON_SYNC);
      }
      else
      {
        debug_log("GET ignored: still booting");
      }
      break;
  }
}

static void poll_link(void)
{
  char ch;
  char line[LINK_MAX_LINE + 1u];
  while (link_uart_read(&ch))
  {
    if (!link_rx_push(&link_rx, ch, line))
    {
      continue;
    }
    link_msg_t msg;
    if (link_parse(line, &msg))
    {
      debug_log("<< %s", line);
      handle_message(&msg);
    }
    else
    {
      debug_log("<< %s (ignored)", line);
    }
  }
}

/* ---- B1 reset button (FR-8). Its EXTI line is not enabled in NVIC, so it is polled. ---- */

static void poll_button(uint32_t now_ms)
{
  bool raw = HAL_GPIO_ReadPin(B1_GPIO_Port, B1_Pin) == GPIO_PIN_RESET; /* pressed = low */
  if (raw != button_raw_last)
  {
    button_raw_last = raw;
    button_change_ms = now_ms;
    return;
  }
  if (raw != button_stable_pressed && (now_ms - button_change_ms) >= BUTTON_DEBOUNCE_MS)
  {
    button_stable_pressed = raw;
    if (raw && phase == APP_RUNNING)
    {
      counter_set(&counter, 0);
      debug_log("B1: count reset");
      send_cnt(LINK_REASON_BTN);
    }
  }
}

/* ---- Sensor faults: ERR,<code> when a fault starts and every ERR_REPEAT_MS while it lasts ---- */

static void report_fault(bool fault, bool *active, uint32_t *last_ms, link_err_t code, uint32_t now_ms)
{
  if (fault && (!*active || (now_ms - *last_ms) >= ERR_REPEAT_MS))
  {
    send_err(code);
    *last_ms = now_ms;
  }
  else if (!fault && *active)
  {
    debug_log("%s fault cleared", code == LINK_ERR_BEAM ? "beam" : "ultrasonic");
  }
  *active = fault;
}

/* ---- Debug trace ---- */

static void trace(uint32_t now_ms)
{
#if APP_DEBUG_TRACE
  if ((now_ms - last_trace_ms) < TRACE_PERIOD_MS)
  {
    return;
  }
  last_trace_ms = now_ms;
  debug_log("ldr=%u lit=%u amb=%u %s | us=%ldcm base=%u %s | %s n=%u/%u",
            beam_last_raw(), beam_lit(), beam_ambient(),
            beam_misaligned() ? "MISALIGNED" : (beam_blocked() ? "BLOCKED" : "clear"),
            (long)us_last_cm(), us_baseline_cm(),
            us_error() ? "NO-ECHO" : (us_blocked() ? "BLOCKED" : "clear"),
            counter_state_name(counter.state), counter_count(&counter), counter.capacity);
#else
  (void)now_ms;
#endif
}

/* ---- ESP32 link health: report lost bytes / receive errors (bad wiring, missing ground) ---- */

static void check_link_health(uint32_t now_ms)
{
  if ((now_ms - last_link_check_ms) < 1000u)
  {
    return;
  }
  last_link_check_ms = now_ms;
  uint32_t dropped = link_uart_dropped();
  uint32_t errors = link_uart_errors();
  if (dropped != reported_rx_dropped || errors != reported_rx_errors)
  {
    debug_log("link: %lu bytes dropped, %lu receive errors so far (check TX/RX/GND wiring)",
              (unsigned long)dropped, (unsigned long)errors);
    reported_rx_dropped = dropped;
    reported_rx_errors = errors;
  }
}

/* ---- Main ---- */

void app_init(void)
{
  uint32_t now = HAL_GetTick();
  debug_log("people counting gate: booting, calibrating sensors (keep the doorway clear)");
  counter_init(&counter, 0);
  count_restored = false;
  last_link_check_ms = now;
  link_rx_init(&link_rx);
  link_uart_init();
  beam_init(now);
  us_init(now);
  HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, GPIO_PIN_RESET);
  button_raw_last = false;
  button_stable_pressed = false;
  phase = APP_CALIBRATING;
  phase_start_ms = now;
  last_trace_ms = now;
}

void app_loop(void)
{
  uint32_t now = HAL_GetTick();

  beam_update(now);
  us_update(now);
  poll_link();
  poll_button(now);

  switch (phase)
  {
    case APP_CALIBRATING:
      if (beam_ready() && (us_ready() || us_error()))
      {
#if BEAM_LASER_SWITCHED
        debug_log("calibrated: lit=%u ambient=%u%s, baseline=%ucm%s", beam_lit(), beam_ambient(),
                  beam_misaligned() ? " (MISALIGNED)" : "", us_baseline_cm(),
                  us_error() ? " (NO ECHO)" : "");
#else
        debug_log("calibrated: lit=%u (laser always on, blocked = %u+ away), baseline=%ucm%s", beam_lit(),
                  (unsigned)BEAM_BLOCK_DELTA, us_baseline_cm(), us_error() ? " (NO ECHO)" : "");
#endif
        if (count_restored)
        {
          phase = APP_RUNNING; /* already got SET during calibration: skip the HELLO wait */
          last_heartbeat_ms = now;
        }
        else
        {
          phase = APP_WAIT_RESTORE;
          phase_start_ms = now;
          last_hello_ms = now - HELLO_PERIOD_MS; /* first HELLO right away */
        }
      }
      break;

    case APP_WAIT_RESTORE:
      if ((now - phase_start_ms) >= HELLO_WINDOW_MS)
      {
        debug_log("no SET from the ESP32: starting at %u", counter_count(&counter));
        phase = APP_RUNNING;
        last_heartbeat_ms = now;
      }
      else if ((now - last_hello_ms) >= HELLO_PERIOD_MS)
      {
        last_hello_ms = now;
        send_hello();
      }
      break;

    case APP_RUNNING:
    default:
    {
      report_fault(beam_misaligned(), &err_beam_active, &err_beam_ms, LINK_ERR_BEAM, now);
      report_fault(us_error(), &err_us_active, &err_us_ms, LINK_ERR_US, now);

      /* Count only while both sensors can be trusted. */
      if (beam_ready() && !beam_misaligned() && us_ready())
      {
        switch (counter_update(&counter, beam_blocked(), us_blocked(), now))
        {
          case COUNTER_EV_IN:
            debug_log("IN -> %u", counter_count(&counter));
            send_cnt(LINK_REASON_IN);
            break;
          case COUNTER_EV_OUT:
            debug_log("OUT -> %u", counter_count(&counter));
            send_cnt(LINK_REASON_OUT);
            break;
          case COUNTER_EV_OUT_AT_ZERO:
            debug_log("OUT ignored: count is already 0");
            break;
          case COUNTER_EV_TIMEOUT:
            debug_log("ignored: second sensor did not trigger within %u ms", (unsigned)DIR_TIMEOUT_MS);
            break;
          case COUNTER_EV_NONE:
          default:
            break;
        }
      }

      if ((now - last_heartbeat_ms) >= HEARTBEAT_MS)
      {
        last_heartbeat_ms = now;
        send_cnt(LINK_REASON_SYNC);
      }
      break;
    }
  }

  /* LD2 on while the room is full (FR-7) */
  HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, counter_is_full(&counter) ? GPIO_PIN_SET : GPIO_PIN_RESET);

  check_link_health(now);
  trace(now);
}
