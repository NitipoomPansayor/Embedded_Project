#include "app_main.h"
#include "app_config.h"
#include "beam.h"
#include "button.h"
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

static button_t button;

/* Room switching (B1 short press -> NEXT): counting pauses until the new room's SET arrives. */
static bool switching;
static uint32_t switch_start_ms;
static uint16_t room_number; /* from ROOM,<k>; 0 = not told yet */

/* LD2 blinks room_number times after a switch, then goes back to the "full" indicator. */
static uint8_t blink_phases;
static bool blink_on;
static uint32_t blink_last_ms;

/* Sensor snapshot to the ESP32 (SNS) for the dashboard */
static uint32_t last_sns_ms;
static char sns_ldr_state;
static char sns_us_state;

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

static void send_next(void)
{
  char line[LINK_MAX_LINE + 2u];
  link_uart_send(line, link_fmt_next(line, sizeof line));
}

static void start_blink(uint16_t times, uint32_t now_ms)
{
  blink_phases = (uint8_t)(2u * (times > 9u ? 9u : times)); /* on + off per blink */
  blink_on = true;
  blink_last_ms = now_ms;
}

static void handle_message(const link_msg_t *msg)
{
  switch (msg->type)
  {
    case LINK_MSG_SET:
      counter_set(&counter, msg->value);
      send_cnt(LINK_REASON_SET);
      if (switching)
      {
        switching = false;
        debug_log("room %u: count is %u, counting resumes", room_number, counter_count(&counter));
        last_heartbeat_ms = HAL_GetTick();
      }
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
    case LINK_MSG_ROOM:
      room_number = msg->value;
      debug_log("now counting room %u of the ESP32's list", room_number);
      start_blink(room_number, HAL_GetTick());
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

/* ---- B1 (FR-8): short press = next room, hold BUTTON_LONG_MS = reset the count.
        Its EXTI line is not enabled in NVIC, so it is polled. ---- */

static void poll_button(uint32_t now_ms)
{
  bool raw = HAL_GPIO_ReadPin(B1_GPIO_Port, B1_Pin) == GPIO_PIN_RESET; /* pressed = low */
  button_event_t ev = button_update(&button, raw, now_ms);
  if (ev == BUTTON_EV_NONE || phase != APP_RUNNING)
  {
    return;
  }
  if (ev == BUTTON_EV_LONG)
  {
    counter_set(&counter, 0);
    debug_log("B1 held: count reset");
    send_cnt(LINK_REASON_BTN);
  }
  else if (!switching)
  {
    debug_log("B1: switching to the next room");
    send_next();
    switching = true;
    switch_start_ms = now_ms;
  }
}

/* ---- Sensor snapshot for the dashboard: every SNS_PERIOD_MS and on any status change ---- */

static void send_sensors(uint32_t now_ms)
{
  char ldr_state = beam_misaligned() ? LINK_SNS_MISALIGNED : (beam_blocked() ? LINK_SNS_BLOCKED : LINK_SNS_CLEAR);
  char us_state = (us_error() || !us_ready()) ? LINK_SNS_NOECHO : (us_blocked() ? LINK_SNS_BLOCKED : LINK_SNS_CLEAR);
  bool changed = ldr_state != sns_ldr_state || us_state != sns_us_state;
  if (!changed && (now_ms - last_sns_ms) < SNS_PERIOD_MS)
  {
    return;
  }
  last_sns_ms = now_ms;
  sns_ldr_state = ldr_state;
  sns_us_state = us_state;
  char line[LINK_MAX_LINE + 2u];
  size_t len = link_fmt_sns(line, sizeof line, beam_last_raw(), ldr_state, us_last_cm(), us_state);
  link_uart_send_quiet(line, len); /* not mirrored: the trace line already shows these values */
}

/* ---- LD2: room-number blinks after a switch, otherwise on while the room is full (FR-7) ---- */

static void update_led(uint32_t now_ms)
{
  if (blink_phases > 0u)
  {
    if ((now_ms - blink_last_ms) >= ROOM_BLINK_MS)
    {
      blink_last_ms = now_ms;
      blink_phases--;
      blink_on = !blink_on;
    }
    HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, (blink_phases > 0u && blink_on) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    return;
  }
  HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, counter_is_full(&counter) ? GPIO_PIN_SET : GPIO_PIN_RESET);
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
  debug_log("ldr=%u lit=%u amb=%u %s | us=%ldcm base=%u %s | %s n=%u/%u room=%u",
            beam_last_raw(), beam_lit(), beam_ambient(),
            beam_misaligned() ? "MISALIGNED" : (beam_blocked() ? "BLOCKED" : "clear"),
            (long)us_last_cm(), us_baseline_cm(),
            us_error() ? "NO-ECHO" : (us_blocked() ? "BLOCKED" : "clear"),
            switching ? "switching" : counter_state_name(counter.state), counter_count(&counter),
            counter.capacity, room_number);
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
  button_init(&button);
  switching = false;
  room_number = 0;
  blink_phases = 0;
  last_sns_ms = now;
  sns_ldr_state = '?';
  sns_us_state = '?';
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

      if (switching)
      {
        /* Waiting for the new room's SET: don't count or send the old room's count. */
        if ((now - switch_start_ms) >= SWITCH_TIMEOUT_MS)
        {
          switching = false;
          last_heartbeat_ms = now;
          debug_log("no reply to NEXT (ESP32 offline?): staying on the current room");
        }
        break;
      }

      send_sensors(now);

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

  update_led(now);
  check_link_health(now);
  trace(now);
}
