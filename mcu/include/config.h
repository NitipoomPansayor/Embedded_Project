#pragma once
// Board wiring and timings that are not secrets (secrets go in secrets.h).

// UART link to the STM32 (docs/system_architecture.md section 3.2): 3.3 V on both sides,
// common ground. ESP32 TX -> STM32 PA10 (USART1 RX), ESP32 RX <- STM32 PA9 (USART1 TX).
#define STM_UART_TX_PIN 17
#define STM_UART_RX_PIN 18
#define STM_UART_BAUD 115200

#define LOG_BAUD 115200               // USB serial log (pio device monitor)
#define WIFI_RETRY_MS 20000           // restart the WiFi connect this often while it is down
                                      // (long enough for a slow campus DHCP to finish)
#define STATUS_LOG_MS 60000           // one status line on the log every minute
