#include "link.h"
#include <stdio.h>
#include <string.h>

void link_rx_init(link_rx_t *rx)
{
  rx->len = 0;
  rx->overflow = false;
}

bool link_rx_push(link_rx_t *rx, char ch, char line[LINK_MAX_LINE + 1u])
{
  if (ch == '\r')
  {
    return false;
  }
  if (ch == '\n')
  {
    bool ok = !rx->overflow && rx->len > 0;
    if (ok)
    {
      memcpy(line, rx->buf, rx->len);
      line[rx->len] = '\0';
    }
    link_rx_init(rx);
    return ok;
  }
  if (rx->len >= LINK_MAX_LINE)
  {
    rx->overflow = true;
    return false;
  }
  rx->buf[rx->len++] = ch;
  return false;
}

/* Strict unsigned decimal: 1 to 5 digits, nothing else, at most LINK_VALUE_MAX. */
static bool parse_value(const char *s, uint16_t *value)
{
  uint32_t v = 0;
  size_t n = 0;
  for (; s[n] != '\0'; n++)
  {
    if (s[n] < '0' || s[n] > '9' || n >= 5u)
    {
      return false;
    }
    v = v * 10u + (uint32_t)(s[n] - '0');
  }
  if (n == 0 || v > LINK_VALUE_MAX)
  {
    return false;
  }
  *value = (uint16_t)v;
  return true;
}

bool link_parse(const char *line, link_msg_t *msg)
{
  if (strcmp(line, "GET") == 0)
  {
    msg->type = LINK_MSG_GET;
    msg->value = 0;
    return true;
  }
  if (strncmp(line, "SET,", 4) == 0 && parse_value(line + 4, &msg->value))
  {
    msg->type = LINK_MSG_SET;
    return true;
  }
  if (strncmp(line, "CAP,", 4) == 0 && parse_value(line + 4, &msg->value))
  {
    msg->type = LINK_MSG_CAP;
    return true;
  }
  if (strncmp(line, "ROOM,", 5) == 0 && parse_value(line + 5, &msg->value) && msg->value >= 1u &&
      msg->value <= 9u)
  {
    msg->type = LINK_MSG_ROOM;
    return true;
  }
  return false;
}

static size_t clamp_len(int n, size_t size)
{
  if (n < 0)
  {
    return 0;
  }
  return ((size_t)n < size) ? (size_t)n : (size == 0 ? 0 : size - 1u);
}

size_t link_fmt_hello(char *out, size_t size)
{
  return clamp_len(snprintf(out, size, "HELLO\n"), size);
}

size_t link_fmt_cnt(char *out, size_t size, uint16_t count, link_reason_t reason)
{
  static const char *const names[] = {"IN", "OUT", "SET", "BTN", "SYNC"};
  const char *name = ((unsigned)reason < sizeof names / sizeof names[0]) ? names[reason] : "SYNC";
  return clamp_len(snprintf(out, size, "CNT,%u,%s\n", (unsigned)count, name), size);
}

size_t link_fmt_err(char *out, size_t size, link_err_t code)
{
  return clamp_len(snprintf(out, size, "ERR,%s\n", code == LINK_ERR_BEAM ? "BEAM" : "US"), size);
}

size_t link_fmt_next(char *out, size_t size)
{
  return clamp_len(snprintf(out, size, "NEXT\n"), size);
}

size_t link_fmt_sns(char *out, size_t size, uint16_t ldr, char ldr_state, int32_t cm, char us_state)
{
  if (cm < -1)
  {
    cm = -1;
  }
  if (cm > 999)
  {
    cm = 999;
  }
  if (ldr > 4095u)
  {
    ldr = 4095u;
  }
  return clamp_len(snprintf(out, size, "SNS,%u,%c,%ld,%c\n", (unsigned)ldr, ldr_state, (long)cm, us_state), size);
}
