# ESP32-S3 gateway

Bridges the STM32 (UART) and Firebase Realtime Database (WiFi). The STM32 owns the count; this board stores a copy in the cloud, sends the STM32 its last count after a reboot, and forwards the admin's capacity and count corrections. Design: [`docs/system_architecture.md`](../docs/system_architecture.md) sections 5 and 6.

PlatformIO + Arduino framework. Library versions are pinned in [`platformio.ini`](platformio.ini).

## Wiring

| ESP32-S3 | STM32 (NUCLEO-F411RE) |
| -------- | --------------------- |
| GPIO17 (TX) | PA10 (USART1 RX, header D2) |
| GPIO18 (RX) | PA9 (USART1 TX, header D8) |
| GND | GND (**required**) |

Both sides are 3.3 V, so wire them directly. Flash and read the log through the board's **UART/COM** USB port.

## Setup

1. Install [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/) (`pip install platformio`) or the PlatformIO IDE extension for VS Code.
2. `cp include/secrets.example.h include/secrets.h` and fill it in: WiFi, the Firebase **Web API key** and database URL, the **device account** (its own email/password user in Firebase Auth) and `ROOM_IDS`, the rooms this gate can count in B1 order. `secrets.h` is gitignored; never commit it.
3. In the Firebase console, allow the device account in each of those rooms: `/devices/<device UID>` = `{"room-101": true, "room-102": true, "room-103": true}`. The rooms must exist (create them on the website's admin page first). Without this the security rules reject every write.

## Commands

| Command | What it does |
| ------- | ------------ |
| `pio run` | Build |
| `pio run -t upload` | Build and flash |
| `pio device monitor` | Serial log, 115200 |
| `pio test -e native` | Unit tests for `lib/protocol` and `lib/bridge` on the PC (needs a native gcc, e.g. MSYS2 on Windows) |

## What it does

- **STM32 → cloud:** each `CNT,<n>,<reason>` becomes one update of `count`, `lastEvent` and `updatedAt` (server time). The 10 s heartbeat (`CNT,<n>,SYNC`) is only written if the count differs from Firebase's. While WiFi or Firebase is down, the latest count is kept and written when the connection is back.
- **STM32 reboot:** on `HELLO` it reads the room's `count` and answers `SET,<n>` plus `CAP,<capacity>`. A missing count (new room) gives `SET,0`; an unexpected reply is retried instead. If `HELLO` arrives before Firebase is ready (both boards powered up together), it answers as soon as Firebase is ready, and until then it does **not** write the STM32's counts, so a fresh 0 can't overwrite the real count.
- **ESP32 reboot:** once Firebase is ready it sends `ROOM`, `CAP` and `GET`, and the STM32 answers with its current count. It stays on the room it was on (saved in flash).
- **Switching rooms (B1 short press → `NEXT`):** waits until the old room's last count is saved, moves to the next room in `ROOM_IDS`, reads its count and sends `ROOM,<k>`, `SET,<n>`, `CAP,<n>`. Ignored while Firebase isn't ready. The old room shows Offline after 60 s.
- **Sensors (`SNS`):** written to `rooms/<id>/sensors` of the active room at most once a second, or at once when a sensor's status changes.
- **Admin correction:** a new `command` sends `SET,<n>`, repeated every 5 s until the STM32 confirms with `CNT,<n>,SET`. Then the count is written and `command` deleted in the same update.
- **Capacity:** every change of `capacity` is forwarded as `CAP,<n>`.
- **Online status:** `lastSeen` (server time) every 20 s, but only while the STM32 has sent something in the last 30 s. A dead STM32 shows as Offline on the website even if the ESP32 is fine.
- **Log:** every protocol line (`<< CNT,5,IN` from the STM32, `>> SET,4` to it), Firebase errors, STM32 `ERR` messages, and a status line every minute (WiFi, Firebase, STM32 alive, unsent count, free heap).

## Code

| Path | Contents |
| ---- | -------- |
| `src/main.cpp` | WiFi, Firebase (FirebaseClient, async), the two streams (`capacity`, `command`), UART |
| `lib/protocol/` | Line protocol from the ESP32 side: line assembly, parsing `HELLO`/`CNT`/`ERR`, formatting `SET`/`CAP`/`GET`, Firebase value parsing. No Arduino code |
| `lib/bridge/` | Every decision above, behind a small `BridgeIO` interface. No Arduino code |
| `include/config.h` | Pins and timings |
| `test/` | Native unit tests (Unity) |

## Security

- The TLS connections to Firebase **don't verify the server certificate** (`setInsecure()`, as in the library's examples). Someone controlling the WiFi network could intercept the device account's password. To close this, embed a root CA (Google Trust Services) or the ESP-IDF certificate bundle and replace `setInsecure()` in `startFirebase()`.
- The device account can only write its own room's `count`, `lastEvent`, `updatedAt`, `lastSeen` and delete its `command` (see `web/database.rules.json`). Give each device its own account.
