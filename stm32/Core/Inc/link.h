#ifndef LINK_H
#define LINK_H

/* STM32 <-> ESP32 line protocol (docs/system_architecture.md section 5): ASCII lines ending
   in \n, \r ignored, at most 32 characters, unknown or malformed lines ignored.
   Pure logic: no HAL, unit-tested on the PC. The UART side is link_uart.c. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LINK_MAX_LINE   32u
#define LINK_VALUE_MAX  10000u

/* ---- Receiving: bytes -> lines ---- */
typedef struct
{
  char buf[LINK_MAX_LINE + 1u];
  uint8_t len;
  bool overflow; /* current line is too long: drop it at the next \n */
} link_rx_t;

void link_rx_init(link_rx_t *rx);
/* Feed one received byte. Returns true when `line` holds a complete, non-empty line. */
bool link_rx_push(link_rx_t *rx, char ch, char line[LINK_MAX_LINE + 1u]);

/* ---- Parsing ESP32 -> STM32 messages ---- */
typedef enum
{
  LINK_MSG_SET, /* SET,<n>: set the count (restore after boot, or admin correction) */
  LINK_MSG_CAP, /* CAP,<n>: room capacity, 0 = not set */
  LINK_MSG_GET, /* GET: reply with CNT,<n>,SYNC */
  LINK_MSG_ROOM /* ROOM,<k>: the gate now counts the k-th room (1-9) of the ESP32's list */
} link_msg_type_t;

typedef struct
{
  link_msg_type_t type;
  uint16_t value;
} link_msg_t;

/* False for anything that is not exactly one of the messages above. */
bool link_parse(const char *line, link_msg_t *msg);

/* ---- Formatting STM32 -> ESP32 messages (each ends with \n; returns the length) ---- */
typedef enum
{
  LINK_REASON_IN,
  LINK_REASON_OUT,
  LINK_REASON_SET,
  LINK_REASON_BTN,
  LINK_REASON_SYNC
} link_reason_t;

typedef enum
{
  LINK_ERR_BEAM, /* beam not aligned */
  LINK_ERR_US    /* no ultrasonic echo at baseline */
} link_err_t;

size_t link_fmt_hello(char *out, size_t size);
size_t link_fmt_cnt(char *out, size_t size, uint16_t count, link_reason_t reason);
size_t link_fmt_err(char *out, size_t size, link_err_t code);
/* NEXT: B1 short press, switch the gate to the next room. */
size_t link_fmt_next(char *out, size_t size);

/* Sensor states in a SNS line. */
#define LINK_SNS_CLEAR      'C'
#define LINK_SNS_BLOCKED    'B'
#define LINK_SNS_MISALIGNED 'M' /* beam only */
#define LINK_SNS_NOECHO     'E' /* ultrasonic only */
/* SNS,<ldr>,<ldr state>,<cm>,<us state>: sensor snapshot for the dashboard. cm = -1: no echo. */
size_t link_fmt_sns(char *out, size_t size, uint16_t ldr, char ldr_state, int32_t cm, char us_state);

#endif /* LINK_H */
