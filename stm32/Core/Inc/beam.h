#ifndef BEAM_H
#define BEAM_H

/* Laser beam sensor: KY-008 laser on PB5 (LASER_EN), KY-018 LDR on PA0 (ADC1 IN0).
   Adapts to room light: every BEAM_AMBIENT_PERIOD_MS the laser goes off briefly to measure
   the ambient level (docs/system_architecture.md section 4.2). */

#include <stdbool.h>
#include <stdint.h>

void beam_init(uint32_t now_ms);
void beam_update(uint32_t now_ms);

bool beam_ready(void);      /* boot calibration finished */
bool beam_blocked(void);    /* debounced; holds its last value while the laser is off */
bool beam_misaligned(void); /* lit and ambient too close: the beam can't be trusted */

/* For the debug trace */
uint16_t beam_last_raw(void);
uint16_t beam_lit(void);
uint16_t beam_ambient(void);

#endif /* BEAM_H */
