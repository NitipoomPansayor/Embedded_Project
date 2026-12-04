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
// Its UID must be mapped to ROOM_ID in /devices.
#define DEVICE_EMAIL "room-101@device.local"
#define DEVICE_PASSWORD "device-account-password"

// Which room this device counts
#define ROOM_ID "room-101"
