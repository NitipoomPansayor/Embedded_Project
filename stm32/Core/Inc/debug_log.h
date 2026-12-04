#ifndef DEBUG_LOG_H
#define DEBUG_LOG_H

/* printf-style lines to the USART2 debug log (ST-LINK virtual COM port, 115200).
   Blocking, so keep it rate-limited: one line costs about 1 ms per 11 characters. */
void debug_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif /* DEBUG_LOG_H */
