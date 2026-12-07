#include "link_uart.h"
#include "debug_log.h"
#include "main.h"

extern UART_HandleTypeDef huart1;

/* Single producer (USART1 RX interrupt) / single consumer (main loop) ring buffer.
   8-bit indices are read and written atomically on Cortex-M4, so no locking is needed. */
#define RX_RING_SIZE 128u /* power of two */
static volatile uint8_t rx_ring[RX_RING_SIZE];
static volatile uint8_t rx_head; /* written by the ISR */
static volatile uint8_t rx_tail; /* written by the main loop */
static uint8_t rx_byte;
static volatile uint32_t rx_dropped;
static volatile uint32_t rx_errors;

static void start_receive(void)
{
  /* HAL_BUSY only means a receive is already running, which is what we want. */
  (void)HAL_UART_Receive_IT(&huart1, &rx_byte, 1);
}

void link_uart_init(void)
{
  rx_head = 0;
  rx_tail = 0;
  start_receive();
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance != USART1)
  {
    return;
  }
  uint8_t next = (uint8_t)((rx_head + 1u) & (RX_RING_SIZE - 1u));
  if (next != rx_tail)
  {
    rx_ring[rx_head] = rx_byte;
    rx_head = next;
  }
  else
  {
    rx_dropped++;
  }
  start_receive();
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance != USART1)
  {
    return;
  }
  /* Overrun, noise or framing error (e.g. the ESP32 rebooting mid-byte): the HAL has aborted
     the receive, so start it again. The protocol drops the damaged line by itself. */
  rx_errors++;
  start_receive();
}

bool link_uart_read(char *ch)
{
  if (rx_tail == rx_head)
  {
    return false;
  }
  *ch = (char)rx_ring[rx_tail];
  rx_tail = (uint8_t)((rx_tail + 1u) & (RX_RING_SIZE - 1u));
  return true;
}

void link_uart_send_quiet(const char *line, size_t len)
{
  /* 32 characters take ~2.8 ms at 115200; 10 ms covers it. */
  if (HAL_UART_Transmit(&huart1, (const uint8_t *)line, (uint16_t)len, 10) != HAL_OK)
  {
    debug_log("link: send failed");
  }
}

void link_uart_send(const char *line, size_t len)
{
  link_uart_send_quiet(line, len);
  /* Mirror without the trailing \n */
  debug_log(">> %.*s", (int)(len > 0 && line[len - 1] == '\n' ? len - 1 : len), line);
}

uint32_t link_uart_dropped(void)
{
  return rx_dropped;
}

uint32_t link_uart_errors(void)
{
  return rx_errors;
}
