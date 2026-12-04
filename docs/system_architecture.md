# System Architecture: People Counting Gate

> Status: **agreed draft**, 2026-11-12. See [requirement.md](requirement.md) for the *what*; this file is the *how*.
> Items marked **(verify)** must be checked against the real hardware or datasheet before relying on them.

## 1. Overview

```
 Corridor side                         Room side
 ┌───────────┐  beam   ┌─────────┐   ┌────────────┐
 │ KY-008    │ ──────► │ KY-018  │   │ Ultrasonic │   (10–20 cm apart, both across the doorway)
 │ laser     │         │ LDR     │   │ HC-SR04    │
 └─────┬─────┘         └────┬────┘   └─────┬──────┘
       │ GPIO               │ ADC          │ GPIO trig + TIM input capture
       └────────────────────┴──────────────┘
                            │
                   ┌────────▼─────────┐   USART1 115200   ┌──────────────┐   WiFi   ┌───────────────────┐
                   │ STM32 NUCLEO-F411RE ├─────────────────►│  ESP32-S3    ├─────────►│ Firebase Realtime │
                   │ owns the count      │◄─────────────────┤  (NodeMCU)   │◄─────────┤ Database + Auth   │
                   └────────┬─────────┘                   └──────────────┘          └─────────┬─────────┘
                            │ USART2 (ST-LINK USB) = debug log                                │ live listener
                            ▼                                                     ┌────────▼────────┐
                         PC terminal                                              │ Website (React) │
                                                                                  │ Firebase Hosting│
                                                                                  └─────────────────┘
```

**Rule of ownership:** the **STM32 owns the live count**. Firebase stores a copy and the admin's settings. The website never writes `count` directly. It sends a command, the ESP32 forwards it, and the STM32 confirms.

## 2. Tech stack

| Part | Choice | Why |
| ---- | ------ | --- |
| STM32 | STM32CubeIDE + CubeMX + HAL, C | Already set up; course standard |
| ESP32-S3 | PlatformIO (VS Code) + Arduino framework, C++ | Library versions pinned in `platformio.ini`, same build for every teammate |
| ESP32 → Firebase | `FirebaseClient` library by mobizt **(verify current version)** | Maintained Firebase RTDB client for ESP32 with auth + streaming |
| Cloud | Firebase Realtime Database + Firebase Auth | Live updates to the web, built-in login, free plan |
| Website | React + Vite, Firebase JS SDK, hosted on Firebase Hosting | Live listeners, public URL, simple deploy |

## 3. Hardware

### 3.1 Parts
| Part | Role |
| ---- | ---- |
| NUCLEO-F411RE (STM32F411RET6) | Reads sensors, runs the counting logic |
| ESP32-S3 (NodeMCU) | WiFi bridge to Firebase |
| KY-008 laser module | Beam emitter, switched by the STM32 (actuator) |
| KY-018 photoresistor module | Beam receiver (light sensor), analog output |
| Ultrasonic module, assumed **HC-SR04** **(verify model)** | Second presence sensor |
| MP1584EN buck converter | 9–12 V → 5 V supply for standalone use |

### 3.2 STM32 pin map (proposed, apply in CubeMX)
| Signal | Pin | Arduino header | Peripheral | Notes |
| ------ | --- | -------------- | ---------- | ----- |
| LDR analog in | PA0 | A0 | ADC1_IN0 | KY-018 powered from **3.3 V** so output ≤ 3.3 V |
| Laser enable | PB5 | D4 | GPIO output | Through NPN switch, see 3.4 |
| Ultrasonic TRIG | PA8 | D7 | GPIO output | 10 µs pulse |
| Ultrasonic ECHO | PB4 | D5 | TIM3_CH1 input capture | **Through voltage divider**, see 3.4 |
| ESP32 link TX | PA9 | D8 | USART1_TX | → ESP32 RX |
| ESP32 link RX | PA10 | D2 | USART1_RX | ← ESP32 TX |
| Debug log | PA2 / PA3 | (D1/D0) | USART2 | ST-LINK virtual COM port (already configured) |
| Full indicator | PA5 | D13 | GPIO output | On-board LD2 (already configured) |
| Reset count | PC13 | — | EXTI13 | On-board B1 (already configured) |
| SWD | PA13 / PA14 / PB3 | — | SYS | Keep free |

ESP32-S3 side: UART1 (`Serial1`) on **GPIO17 (TX) / GPIO18 (RX)**, set in `mcu/include/config.h`. 3.3 V logic on both sides, so wire them directly: STM32 TX → ESP32 RX, STM32 RX ← ESP32 TX, and **connect the grounds**.

### 3.3 Power
- **Development:** both boards on USB. The NUCLEO's 5 V pin can feed the HC-SR04 and the laser.
- **Standalone / demo:** 9–12 V adapter → **MP1584EN set to 5.0 V** → 5 V rail feeding the NUCLEO (E5V input, jumper JP5 moved to E5V **(verify in UM1724)**), the ESP32-S3 5 V pin, the HC-SR04 and the laser. KY-018 stays on the NUCLEO's 3.3 V pin.
- ⚠️ **Adjust and measure the MP1584EN output with a multimeter before connecting any board.** These modules often ship set to a higher voltage.
- All grounds are common.

### 3.4 Hardware risks
| Risk | Mitigation |
| ---- | ---------- |
| The KY-008 can draw ~20–40 mA **(verify by measuring)**. An STM32 pin should not source more than a few mA. | Switch the laser with an NPN transistor (e.g. 2N2222 / S8050, ~1 kΩ base resistor from PB5), laser powered from 5 V. |
| HC-SR04 ECHO is 5 V; the STM32 is 3.3 V. | Voltage divider on ECHO (e.g. 1 kΩ series + 2 kΩ to GND). |
| LDRs react slowly (tens of ms) and room light changes the reading. | Slow laser on/off cycle with an adaptive threshold (§4.2), and a short tube or tape shroud around the LDR facing the laser. |

## 4. STM32 firmware

### 4.1 Structure
CubeMX-generated files stay as they are; our code goes in **USER CODE** blocks and in our own modules:

| File (in `stm32/Core/Src`, header in `Core/Inc`) | Job | Depends on HAL? |
| ------------------------------------------------- | --- | --------------- |
| `app_main.c` | `app_init()` / `app_loop()` called from `main.c` USER CODE blocks: boot sequence, scheduling, protocol handling, B1 (polled: short press = `NEXT` room, hold 2 s = reset), room switching, `SNS` sensor snapshots, LD2 (full indicator; blinks k times after `ROOM,k`), `ERR` reporting, debug trace | yes |
| `button.c` | B1 press classifier: debounced short press vs. 2 s hold | **no** |
| `app_config.h` | Every tunable (timings, thresholds, margins) in one place | no |
| `beam.c` | Laser on/off cycle, ADC read, lit/ambient levels → `beam_blocked()`, `beam_misaligned()` | yes |
| `ultrasonic.c` | Non-blocking ping, echo capture ISR, baseline → `us_blocked()`, `us_error()` | yes |
| `sensor_logic.c` | Threshold, debounce, running-average and baseline math, and the beam tracker (all of the beam's run-time decisions), used by `beam.c` / `ultrasonic.c` | **no** |
| `counter.c` | Direction state machine and count | **no** |
| `link.c` | Line protocol: assemble received bytes into lines, parse `SET`/`CAP`/`GET`, format `HELLO`/`CNT`/`ERR` | **no** |
| `link_uart.c` | USART1 transport: RX interrupt into a 128-byte ring buffer, blocking TX (≤ 3 ms a line), mirrors every line to the debug log | yes |
| `debug_log.c` | `debug_log()` printf-style lines to USART2 | yes |

Rules: no `HAL_Delay` in the main loop (use `HAL_GetTick()` timestamps); keep interrupt handlers short; no dynamic memory.

The HAL-free modules are unit-tested on a PC: `stm32/tests/run_tests.sh` (needs a native `gcc`, e.g. MSYS2 on Windows).

Debug log (USART2, ST-LINK virtual COM port, 115200): boot and calibration results, every count event, every protocol line (`>> CNT,5,IN`, `<< SET,4`), and with `APP_DEBUG_TRACE` a sensor line every 500 ms (raw LDR, lit, ambient, distance, baseline, state machine state, count/capacity).

### 4.2 Beam sensor (laser + LDR)
- The laser is **on** by default.
- Every **2 s**, the STM32 turns the laser **off for ~100 ms** and reads the LDR. This is the **ambient** level.
- With the laser on, the reading with an unbroken beam is the **lit** level. It starts as the average of 8 samples at boot, then follows unbroken-beam readings as a slow running average (weight 1/16), so it tracks slow drift without learning a blocked beam.
- Threshold = midpoint between ambient and lit. The beam counts as **blocked** when the reading moves past the threshold for **2 samples in a row** (sample every 10 ms); it clears the same way.
- If lit and ambient are less than `BEAM_MIN_GAP` (200 ADC counts, **tune on the hardware**) apart, the laser is misaligned: send `ERR,BEAM` (and every 10 s while it lasts) and stop counting until it recovers.
- Detection pauses during the 100 ms "off" window and for 60 ms after the laser comes back on (the LDR is slow to rise). The blocked state holds its last value meanwhile. The off window never starts while the beam is blocked, not even on the first (not yet debounced) blocked sample, so it can't cut into a crossing.
- **Stuck recovery:** if the beam stays "blocked" for more than **4 s** (`BEAM_STUCK_MS`, longer than any crossing), the room light has most likely changed so the unbroken beam now reads past the old midpoint (e.g. lights switched off). The STM32 then re-measures ambient anyway and re-learns the lit level from scratch. If someone really stands in the beam, the new gap comes out too small: the beam reports misaligned (`ERR,BEAM`, counting paused) and recovers within about half a second once they step away.

The ADC direction (whether more light gives a higher or lower value) depends on the KY-018 wiring. Use the difference |lit − ambient| so the code works either way. (On the team's board, more light gives a *lower* value: about 70 with the laser on the LDR, about 1350 with room light only.)

**Always-on laser mode** (`BEAM_LASER_SWITCHED 0` in `app_config.h`, the current setting): the team has no transistor yet, so the laser is wired straight to 5 V and GND and the STM32 can't switch it off. Then:
- There is no ambient measurement. At boot the STM32 learns the lit level (laser on the LDR, doorway clear).
- **Blocked** = the reading is at least `BEAM_BLOCK_DELTA` (300 ADC counts, **tune**) away from the lit level, for 2 samples in a row. Small drifts (room light) are followed by the lit level.
- Blocked for more than 4 s: the current reading becomes the new lit level (room light changed for good). The old level is remembered, so if the reading returns to it (someone who stood in the beam steps away), it is restored at once.
- Misalignment can't be detected (no `ERR,BEAM`), and `amb` in the trace shows the last reading while blocked instead of room light.
- This weakens FR-5 (the laser is no longer an MCU-controlled actuator). With an NPN transistor fitted (§3.4), set `BEAM_LASER_SWITCHED 1` to return to the switched design.

### 4.3 Ultrasonic
- Ping every **60 ms** (HC-SR04 minimum cycle). Non-blocking: one loop pass sends the 10 µs trigger, later passes pick up the echo or give up after the timeout.
- Echo pulse width is measured with TIM3 input capture at a 1 µs tick; distance (cm) ≈ µs / 58. The channel waits for the rising edge, then the ISR switches it to falling (and back), so the edge type comes from the ISR state rather than a pin read. The state is reset before every ping, and once a ping has its echo the ISR ignores further edges (a second echo or a glitch) until the next ping.
- At boot, average 10 pings of the empty doorway → **baseline**. If fewer than 5 of them have an echo, send `ERR,US` (and every 10 s) and retry every 5 s; counting waits for a baseline.
- **Blocked** when distance < baseline − 15 cm for **2 pings in a row**. No echo (timeout 25 ms) counts as "not blocked". So does an echo width outside the HC-SR04’s 2–400 cm range (116–23200 µs), which can only be a glitch.

### 4.4 Direction state machine
```
           beam blocked                    ultrasonic blocked
 IDLE ─────────────────────► WAIT_US ─────────────────────────► count IN  ─┐
   │                            │ 1.5 s timeout                             │
   │                            ▼                                           ▼
   │                        WAIT_CLEAR ◄─────────────────────────────── WAIT_CLEAR
   │  ultrasonic blocked                    beam blocked                    │
   └───────────────────────► WAIT_BEAM ──────────────────────► count OUT ───┤
                                │ 1.5 s timeout                             │
                                └──────────► WAIT_CLEAR                     │
 WAIT_CLEAR: wait until both sensors are clear for 200 ms, then IDLE ◄──────┘
```
- `count OUT` at 0 does nothing (never negative).
- Laser is mounted on the **corridor side**, ultrasonic on the **room side**, **10–20 cm** apart.
- Every count change → send `CNT` (§5), update LD2 (`count >= capacity && capacity > 0`).

### 4.5 Boot sequence
1. Init peripherals, laser on, measure ultrasonic baseline and the beam levels.
2. Send `HELLO` every 1 s for up to **5 s**, waiting for `SET` (restored count). Counting is paused in this window. If a `SET` already arrived during step 1, skip this wait.
3. If `SET` arrives, use it. Otherwise start at 0.
   Until counting starts, `GET` is ignored: the count may still be the boot 0, and answering would let the ESP32 overwrite the real count in Firebase.
4. Start counting. Send `CNT,<n>,SYNC` every 10 s as a heartbeat.

## 5. STM32 ↔ ESP32 protocol

UART, **115200 8N1**, ASCII lines ending in `\n` (ignore `\r`). Max 32 characters per line. Unknown or malformed lines are ignored. No ACKs are needed: every message carries an absolute value, and the heartbeat repeats it.

| Direction | Message | Meaning |
| --------- | ------- | ------- |
| STM32 → ESP32 | `HELLO` | STM32 just booted, asking for its last count |
| STM32 → ESP32 | `CNT,<n>,<reason>` | Current count. `reason` = `IN`, `OUT`, `SET`, `BTN`, `SYNC` |
| STM32 → ESP32 | `ERR,<code>` | Sensor problem: `BEAM` (beam not aligned), `US` (no ultrasonic echo at baseline) |
| STM32 → ESP32 | `NEXT` | B1 short press: switch the gate to the next room. The STM32 pauses counting until the new room's `SET` (5 s timeout) |
| STM32 → ESP32 | `SNS,<ldr>,<l>,<cm>,<u>` | Sensor snapshot for the dashboard, every 1 s and on any status change. `l` = `C` clear / `B` blocked / `M` misaligned; `cm` = -1 for no echo; `u` = `C` / `B` / `E` (no echo). Example `SNS,3000,C,30,C` |
| ESP32 → STM32 | `SET,<n>` | Set count to n (restore after boot or a room switch, or admin correction) |
| ESP32 → STM32 | `CAP,<n>` | Room capacity (0 = not set). Used for LD2 |
| ESP32 → STM32 | `GET` | Ask for the current count. STM32 replies `CNT,<n>,SYNC` (only once it is counting; ignored while booting) |
| ESP32 → STM32 | `ROOM,<k>` | The gate now counts room number k (1–9) of the ESP32's list. LD2 blinks k times |

Example:
```
STM32: HELLO
ESP32: SET,4
ESP32: CAP,30
STM32: CNT,4,SET
STM32: CNT,5,IN
STM32: CNT,5,SYNC
STM32: NEXT            (B1 short press)
ESP32: ROOM,2
ESP32: SET,0           (room 2's count)
ESP32: CAP,20
STM32: CNT,0,SET
```

**Any change to this table must be made in the STM32 code, the ESP32 code and this file in the same commit.**

## 6. ESP32 firmware

- Settings in `mcu/include/secrets.h` (gitignored), copied from `secrets.example.h`: WiFi SSID/password, Firebase API key, database URL, device account email/password, and `ROOM_IDS`, the rooms this gate can count (1–9, in B1 order).
- Signs in with its own **device account**, which `/devices/<uid>` allows in each of those rooms.
- **One gate, several rooms:** the gate counts one room at a time. `NEXT` (B1 short press) moves to the next room in `ROOM_IDS`, wrapping round: the ESP32 waits until the old room's last count is saved, moves the `capacity`/`command` streams, reads the new room's count and replies `ROOM,<k>`, `SET,<n>`, `CAP,<n>` (like a restore). The active room is kept in flash (NVS), so an ESP32 reboot stays on it. `NEXT` is ignored while Firebase is not ready. The room left behind gets no more `lastSeen`, so the dashboard shows it Offline after 60 s.
- **Sensor status (`SNS`):** written to `rooms/<id>/sensors` of the active room, at most once a second, or at once when a status changes. Not written before a restore or switch completes.
- Board: generic ESP32-S3 with a 4 MB flash layout (works on any S3 module); flashed and logged through its UART/COM USB port. Library: FirebaseClient 2.2.13 (async, non-blocking).
- On boot: connect WiFi + Firebase → send `CAP` and `GET` to the STM32 (the STM32 may still be running).
- On `HELLO` from the STM32: read `/rooms/<ROOM_ID>/count` and reply `SET,<n>` and `CAP,<capacity>` (`SET` only in reply to `HELLO` or a `command`; only a `null` count, i.e. a new room, gets `SET,0`; any other unexpected reply counts as a failed read and is retried, never `SET,0`). If `HELLO` arrives before Firebase is ready (both boards powered on together, WiFi takes longer than the STM32's 5 s window), the ESP32 remembers it and replies once Firebase is ready. Until then it doesn't write the STM32's counts, so the STM32's fresh 0 can't overwrite the real count. People counted in that gap are lost (seconds, at boot).
- On `CNT`: write `count`, `lastEvent`, `updatedAt` (server timestamp) in one update. A heartbeat (`CNT,<n>,SYNC`) is written only if `n` differs from the count Firebase already holds, so `updatedAt` stays "last count change" and the heartbeat costs no database write. (It still proves the STM32 is alive for `lastSeen`.)
- Every 20 s: write `lastSeen` (server timestamp), **only while the STM32 has sent a line in the last 30 s** (its heartbeat is 10 s). So the website shows Offline when the gate itself is dead, not only when the ESP32 is.
- Listens (stream) on `/rooms/<ROOM_ID>/capacity` → `CAP`, and on `/rooms/<ROOM_ID>/command` → `SET`, resent every 5 s until the STM32 confirms with `CNT,<n>,SET`. Then it writes the count and deletes `command` in the same update.
- If WiFi/Firebase is down, it keeps the latest `CNT` and writes it after reconnecting. Failed reads/writes are retried after 2 s.
- `ERR,<code>` from the STM32 is only logged (there is no error field in the data model yet).
- Mirrors protocol traffic to its USB serial for debugging (`<< ` from the STM32, `>> ` to it), plus a status line every minute.
- The decisions above live in `mcu/lib/bridge` (no Arduino code) and are unit-tested with `pio test -e native`.
- Known gap: the TLS connection doesn't verify Firebase's certificate yet (`setInsecure()`); see `mcu/README.md`.

## 7. Firebase

### 7.1 Data model (Realtime Database)
```jsonc
{
  "rooms": {
    "room-101": {
      "name": "Room 101",
      "capacity": 30,          // set by admin, 0 = not set
      "count": 12,             // written by the device only
      "lastEvent": "IN",       // IN | OUT | SET | BTN | SYNC
      "updatedAt": 1763000000000,  // server timestamp of last count change
      "lastSeen": 1763000005000,   // server timestamp of last heartbeat
      "command": { "type": "setCount", "value": 0 },  // optional, written by admin, deleted by device
      "sensors": {                 // written by the device about once a second
        "ldr": 3000, "ldrState": "clear",        // clear | blocked | misaligned
        "us": 30,    "usState": "clear",         // cm, -1 = no echo; clear | blocked | noecho
        "at": 1763000005000                       // server timestamp
      }
    }
  },
  "admins":  { "<adminUid>": true },
  "devices": { "<deviceUid>": { "room-101": true, "room-102": true, "room-103": true } }  // rooms the device may write
}
```
Room status is **computed on the website** from `count` and `capacity` and is not stored.

### 7.2 Security rules
The rules are in [`web/database.rules.json`](../web/database.rules.json) and tested against the emulator in `web/tests/rules.test.ts` (`npm run test:rules`). "Admin" = `/admins/<uid>` is `true`; "device of the room" = `/devices/<uid>/<roomId>` is `true` (one device may list several rooms).

| Path | Read | Write |
| ---- | ---- | ----- |
| `rooms` | anyone | — |
| `rooms/<id>` (whole room) | | admin, **delete only** |
| `name`, `capacity` | | admin. Room ids are `a-z 0-9 -`, max 32; a room is created by writing `name` + `capacity` together |
| `command` | | admin (room must exist); its device may only delete it |
| `count`, `lastEvent`, `updatedAt`, `lastSeen`, `sensors` | | that room's device only, and only while the room exists |
| `admins/<uid>` | that user (so the website can tell if they are an admin) | — |
| `devices` | — | — |

RTDB write rules cascade (a grant on a parent can't be taken back on a child), so admins get **no** write on the whole room except a delete. That is what keeps admins from writing `count` directly (FR-20). Values are validated: whole numbers ≥ 0, `lastEvent` one of `IN|OUT|SET|BTN|SYNC`, timestamps not in the future, `sensors` complete with `ldr` 0–4095, `us` -1–999 and known states, no unknown fields.

`admins` and `devices` entries are added by hand in the Firebase console (see `web/README.md`).

Project: `people-counting-gate`, Realtime Database in **asia-southeast1**.

## 8. Website

React + Vite + TypeScript, Tailwind CSS, React Router. Setup and commands: [`web/README.md`](../web/README.md).

- **Dashboard `/`** (public): grid of room cards (1 column on phones, 2–3 wider). Each card shows the name, big `count / capacity`, a status chip (Empty = outlined grey, Available = green, Full = red), a fill bar, and "updated X ago". If `now − lastSeen > 60 s` (or the device was never seen) the chip becomes **Offline**, the count turns grey and the card says when the device was last seen. A line above the cards sums the people in online rooms. Live via `onValue('/rooms')`.
- **Sensor row** on each card: "Light (LDR) 3000 · Clear" and "Ultrasonic 30 cm · Clear" (Blocked in the accent colour; Misaligned / No echo as a warning), from `rooms/<id>/sensors`. Shown only while the room is online; an offline room shows dashes, so old readings never look live.
- **Time:** `now` is the Firebase server time (local clock + `.info/serverTimeOffset`), so a phone with a wrong clock still shows Offline correctly.
- **Admin `/admin`** (Firebase Auth email/password, must be in `/admins`): add a room (name, id, capacity; the id is filled in from the name), rename, set capacity, correct or reset the count (writes `command`; shows "Waiting for the device…" until the device deletes it), delete a room (two-step confirm). A signed-in non-admin sees their user ID to give to the project owner. The admin page and Firebase Auth are lazy-loaded, so the public dashboard downloads less.
- Firebase web config comes from `web/.env` (`VITE_FIREBASE_*`), with `web/.env.example` committed.
- **Local demo:** `npm run dev:emulators` runs the site against the Firebase emulators with demo rooms and a simulated device (heartbeat + applies `command`), no real project needed.
- Deploy: `npm run deploy` (build → Firebase Hosting + database rules).

## 9. Repository layout (target)

```
stm32/   CubeIDE project. Our code: Core/Src/app_*.c, beam.c, ultrasonic.c, counter.c, link.c
mcu/     PlatformIO project: platformio.ini, src/main.cpp, include/secrets.example.h
web/     Vite + React app, firebase.json, database.rules.json, .env.example
docs/    requirement.md, system_architecture.md (course PDF is gitignored)
AI.md    shared instructions for AI assistants (CLAUDE.md / GEMINI.md point to it)
```

## 10. CubeMX configuration

Done in `Embedded_Project.ioc`:
- ADC1 IN0 on PA0 (single conversion, software trigger), sampling time **144 cycles**. The KY-018 output resistance is several kΩ, which is too high for short sampling times (3 cycles gave wrong, noisy readings).
- TIM3 CH1 input capture on PB4, 1 MHz tick (prescaler 83), rising edge at init (the firmware switches between rising and falling at runtime), input filter **15** (fDTS/32, N=8, ~3 µs) to reject glitches on the ECHO line
- GPIO outputs PB5 (`LASER_EN`) and PA8 (`US_TRIG`)
- USART1 on PA9 (`ESP_TX`) / PA10 (`ESP_RX`), 115200 8N1, for the ESP32 link
- NVIC: TIM3 and USART1 interrupts

B1's EXTI line is **not** enabled in NVIC; the firmware polls B1 (fine for a reset button).
