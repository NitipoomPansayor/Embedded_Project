#include "debug_log.h"
#include "main.h"
#include <stdarg.h>
#include <stdio.h>

extern UART_HandleTypeDef huart2;

void debug_log(const char *fmt, ...)
{
  char line[112];
  va_list args;
  va_start(args, fmt);
  int n = vsnprintf(line, sizeof line - 2u, fmt, args);
  va_end(args);
  if (n < 0)
  {
    return;
  }
  size_t len = ((size_t)n < sizeof line - 2u) ? (size_t)n : sizeof line - 3u;
  line[len++] = '\r';
  line[len++] = '\n';
  /* A dropped debug line is acceptable; never stall the loop for long. */
  (void)HAL_UART_Transmit(&huart2, (uint8_t *)line, (uint16_t)len, 20);
}
