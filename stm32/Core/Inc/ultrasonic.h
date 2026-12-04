#ifndef ULTRASONIC_H
#define ULTRASONIC_H

/* HC-SR04 ultrasonic sensor: TRIG on PA8 (US_TRIG), ECHO on PB4 (TIM3 CH1 input capture,
   1 MHz tick). Non-blocking: a ping is started in one loop pass and its echo collected in a
   later one (docs/system_architecture.md section 4.3). */

#include <stdbool.h>
#include <stdint.h>

void us_init(uint32_t now_ms);
void us_update(uint32_t now_ms);

bool us_ready(void);   /* baseline of the empty doorway measured */
bool us_error(void);   /* baseline failed (too few echoes); retried every US_BASELINE_RETRY_MS */
bool us_blocked(void); /* debounced */

/* For the debug trace */
int32_t us_last_cm(void); /* US_NO_ECHO (-1) if the last ping had no echo */
uint16_t us_baseline_cm(void);

#endif /* ULTRASONIC_H */
