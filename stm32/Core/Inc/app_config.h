#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* Every tunable of the counting gate in one place (docs/system_architecture.md section 4).
   Values marked "tune" need checking on the real hardware. */

/* ---- Beam: KY-008 laser + KY-018 LDR (section 4.2) ---- */
/* How the laser is wired:
   1 = switched: laser powered from 5 V through an NPN transistor driven by PB5. The STM32 turns
       it off every 2 s to measure room light (ambient), as in the design (FR-5).
   0 = always on: laser wired straight to 5 V and GND (no transistor). The STM32 can't turn it
       off, so it learns the "laser on the LDR" level and calls the beam blocked when the reading
       moves BEAM_BLOCK_DELTA away from it. */
#ifndef BEAM_LASER_SWITCHED
#define BEAM_LASER_SWITCHED       0
#endif
#define BEAM_BLOCK_DELTA          300u   /* tune (always-on mode): ADC counts away from the lit level = blocked */

#define BEAM_SAMPLE_MS            10u    /* read the LDR every 10 ms */
#define BEAM_DEBOUNCE_SAMPLES     2u     /* blocked/clear only after 2 samples in a row */
#define BEAM_AMBIENT_PERIOD_MS    2000u  /* re-measure room light every 2 s ... */
#define BEAM_OFF_MS               100u   /* ... with the laser off for 100 ms */
#define BEAM_SETTLE_MS            60u    /* LDRs react slowly: wait after the laser comes back on */
#define BEAM_AVG_SAMPLES          4u     /* ADC readings averaged for one ambient/lit level */
#define BEAM_LIT_INIT_SAMPLES     8u     /* samples for the first lit level at boot */
#define BEAM_LIT_EMA_SHIFT        4u     /* lit level follows unblocked readings, weight 1/16 */
#define BEAM_MIN_GAP              200u   /* tune: min |lit - ambient| (12-bit ADC counts) to trust the beam */
#define BEAM_STUCK_MS             4000u  /* "blocked" longer than any crossing: re-measure and re-learn
                                            (room lights changed, or someone stands in the beam) */

/* ---- Ultrasonic: HC-SR04 (section 4.3) ---- */
#define US_PING_PERIOD_MS         60u    /* HC-SR04 minimum measurement cycle */
#define US_ECHO_TIMEOUT_MS        25u    /* no falling edge by then = no echo (~4.3 m) */
#define US_TRIG_PULSE_US          10u
#define US_ECHO_MIN_US            116u   /* 2 cm, HC-SR04 minimum range */
#define US_ECHO_MAX_US            23200u /* 400 cm, maximum range; widths outside = glitch */
#define US_BASELINE_PINGS         10u    /* pings of the empty doorway at boot */
#define US_BASELINE_MIN_VALID     5u     /* fewer valid echoes than this = ERR,US */
#define US_BASELINE_RETRY_MS      5000u
#define US_BLOCK_MARGIN_CM        15u    /* blocked when distance < baseline - 15 cm */
#define US_DEBOUNCE_PINGS         2u

/* ---- Direction state machine (section 4.4) ---- */
#define DIR_TIMEOUT_MS            1500u  /* second sensor must trigger within 1.5 s (FR-3) */
#define CLEAR_HOLD_MS             200u   /* both sensors clear this long before the next person */
#define COUNT_MAX                 10000u

/* ---- ESP32 link and app (sections 4.5 and 5) ---- */
#define HELLO_PERIOD_MS           1000u
#define HELLO_WINDOW_MS           5000u
#define HEARTBEAT_MS              10000u
#define ERR_REPEAT_MS             10000u /* repeat ERR,<code> while the fault lasts */
#define BUTTON_DEBOUNCE_MS        50u
#define BUTTON_LONG_MS            2000u  /* B1 held this long = reset the count; shorter = next room */
#define SWITCH_TIMEOUT_MS         5000u  /* after NEXT, wait this long for the new room's SET */
#define SNS_PERIOD_MS             1000u  /* sensor snapshot (SNS) to the ESP32; also sent on any change */
#define ROOM_BLINK_MS             250u   /* LD2 blink on/off time when showing the active room number */

/* Sensor trace line on the USART2 debug log every TRACE_PERIOD_MS (0 = off). Each line blocks
   the loop for ~7 ms, so set it to 0 when measuring counting accuracy (NFR-2). */
#define APP_DEBUG_TRACE           1
#define TRACE_PERIOD_MS           500u

#endif /* APP_CONFIG_H */
