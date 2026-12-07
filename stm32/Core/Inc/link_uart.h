#ifndef LINK_UART_H
#define LINK_UART_H

/* USART1 transport for the ESP32 link (PA9 TX, PA10 RX, 115200 8N1).
   Receiving is interrupt driven into a ring buffer; sending is a short blocking write.
   Every line sent or received is mirrored to the debug log as ">> ..." / "<< ...". */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void link_uart_init(void);
/* Next received byte, if any. Call from the main loop only. */
bool link_uart_read(char *ch);
/* Send one formatted line (ending in \n). */
void link_uart_send(const char *line, size_t len);
/* Same, but not mirrored to the debug log (for the 1 s SNS sensor snapshot). */
void link_uart_send_quiet(const char *line, size_t len);
/* Bytes lost because the ring buffer was full, and receive errors (overrun, noise, framing). */
uint32_t link_uart_dropped(void);
uint32_t link_uart_errors(void);

#endif /* LINK_UART_H */
