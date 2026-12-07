// Copy this file to secrets.h (gitignored) and fill in the real values.
// Never commit secrets.h.
#pragma once

// WiFi
#define WIFI_SSID "your-wifi-name"
#define WIFI_PASSWORD "your-wifi-password"

// Firebase (console → Project settings → Your apps → Web app config)
#define FIREBASE_API_KEY "your-web-api-key"
#define FIREBASE_DATABASE_URL "https://people-counting-gate-default-rtdb.asia-southeast1.firebasedatabase.app"

// This device's own Firebase Auth account (console → Authentication → Users).
// Its UID must be allowed in every room below: /devices/<uid>/<roomId> = true.
#define DEVICE_EMAIL "room-101@device.local"
#define DEVICE_PASSWORD "device-account-password"

// The rooms this gate can count, in B1 (blue button) order: a short press on the STM32 moves to
// the next one. 1 to 9 rooms. A gate fixed to one room lists just that room.
#define ROOM_IDS {"room-101", "room-102", "room-103"}
