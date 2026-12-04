// ESP32-S3 gateway: STM32 <-> Firebase Realtime Database (docs/system_architecture.md section 6).
// Everything here is wiring; the decisions live in lib/bridge (unit-tested with pio test -e native).
// The loop never blocks: WiFi, sign-in and Firebase requests are all asynchronous.

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include <FirebaseClient.h>

#include "bridge.h"
#include "config.h"
#include "protocol.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copy include/secrets.example.h to include/secrets.h and fill in your WiFi, Firebase and device account."
#endif

#ifndef ROOM_IDS
#error "secrets.h: replace ROOM_ID with ROOM_IDS, e.g. #define ROOM_IDS {\"room-101\", \"room-102\"} (see secrets.example.h)"
#endif

// The rooms this gate can count, in B1 order. The device account must be allowed in each one
// (/devices/<uid>/<roomId> = true).
static const char* const kRooms[] = ROOM_IDS;
static constexpr size_t kRoomCount = sizeof kRooms / sizeof kRooms[0];
static_assert(kRoomCount >= 1 && kRoomCount <= bridge::kMaxRooms, "ROOM_IDS must list 1 to 9 rooms");

static String roomPath(size_t room) {
  return String("/rooms/") + kRooms[room < kRoomCount ? room : 0];
}

static Preferences prefs;  // remembers the active room across ESP32 reboots

// One TLS connection for normal requests, one per stream (a stream keeps its connection open).
static WiFiClientSecure sslMain, sslCapacity, sslCommand;
static AsyncClientClass aClient(sslMain), capacityStream(sslCapacity), commandStream(sslCommand);
static UserAuth userAuth(FIREBASE_API_KEY, DEVICE_EMAIL, DEVICE_PASSWORD, 3000 /* token refresh, s */);
static FirebaseApp app;
static RealtimeDatabase Database;

static HardwareSerial& stm = Serial1;
static protocol::LineAssembler stmLines;

static void onFirebaseResult(AsyncResult& result);
static void startStreams(size_t room);

// ---- What the bridge asks for ----

class GatewayIO : public bridge::BridgeIO {
 public:
  void sendToStm(const char* line, size_t len) override {
    stm.write(reinterpret_cast<const uint8_t*>(line), len);
    Serial.printf(">> %.*s\n", static_cast<int>(len > 0 && line[len - 1] == '\n' ? len - 1 : len), line);
  }

  void readCount(size_t room) override {
    Database.get(aClient, roomPath(room) + "/count", onFirebaseResult, false, "restore");
  }

  void writeCount(size_t room, uint16_t count, protocol::Reason reason, bool clearCommand) override {
    // One update, so the website never sees the count without its timestamp (or a corrected
    // count with the old command still pending).
    char json[128];
    snprintf(json, sizeof json, "{\"count\":%u,\"lastEvent\":\"%s\",\"updatedAt\":{\".sv\":\"timestamp\"}%s}",
             static_cast<unsigned>(count), protocol::reasonName(reason), clearCommand ? ",\"command\":null" : "");
    Database.update(aClient, roomPath(room), object_t(json), onFirebaseResult, "count");
  }

  void writeLastSeen(size_t room) override {
    Database.set<object_t>(aClient, roomPath(room) + "/lastSeen", object_t("{\".sv\":\"timestamp\"}"),
                           onFirebaseResult, "lastSeen");
  }

  void writeSensors(size_t room, const protocol::Sensors& s) override {
    char json[160];
    snprintf(json, sizeof json,
             "{\"ldr\":%u,\"ldrState\":\"%s\",\"us\":%d,\"usState\":\"%s\",\"at\":{\".sv\":\"timestamp\"}}",
             static_cast<unsigned>(s.ldr), protocol::sensorStateName(s.ldrState), static_cast<int>(s.cm),
             protocol::sensorStateName(s.usState));
    Database.set<object_t>(aClient, roomPath(room) + "/sensors", object_t(json), onFirebaseResult, "sensors");
  }

  void switchStreams(size_t room) override {
    capacityStream.stopAsync(true);
    commandStream.stopAsync(true);
    startStreams(room);
  }

  void saveRoomIndex(size_t room) override { prefs.putUChar("room", static_cast<uint8_t>(room)); }

  void log(const char* text) override { Serial.println(text); }
};

static GatewayIO io;
static bridge::Bridge* gate = nullptr;  // created in setup(), once the saved room is known

// ---- Firebase results (requests and stream events) ----

static void handleCommandJson(const char* json) {
  uint16_t value = 0;
  bool present = protocol::parseCommandJson(json, &value);
  if (present) Serial.printf("admin correction: set count to %u\n", value);
  gate->onCommand(present, value, millis());
}

static void onFirebaseResult(AsyncResult& result) {
  if (!result.isResult()) return;
  const String task = result.uid();

  if (result.isError()) {
    Serial.printf("firebase %s failed: %s (code %d)\n", task.c_str(), result.error().message().c_str(),
                  result.error().code());
    if (task == "restore") gate->onRestoreFailed(millis());
    if (task == "count") gate->onCountWritten(false, millis());
    return;
  }
  if (!result.available()) return;

  RealtimeDatabaseResult& db = result.to<RealtimeDatabaseResult>();

  if (task == "restore") {
    uint16_t count = 0;
    switch (protocol::parseRestoreValue(result.c_str(), &count)) {
      case protocol::RestoreValue::Count:
        gate->onRestoreCount(true, count);
        break;
      case protocol::RestoreValue::Missing:  // new room: no count yet
        gate->onRestoreCount(false, 0);
        break;
      case protocol::RestoreValue::Invalid:  // never reset the room to 0 on a glitch: retry
        Serial.printf("restore: unexpected reply \"%s\", retrying\n", result.c_str());
        gate->onRestoreFailed(millis());
        break;
    }
  } else if (task == "count") {
    gate->onCountWritten(true, millis());
  } else if (task == "commandGet") {
    handleCommandJson(result.c_str());
  } else if (db.isStream()) {
    const String event = db.event();
    if (event != "put" && event != "patch") return;  // keep-alive, cancel, auth_revoked
    const String path = db.dataPath();
    const String data = db.to<String>();
    if (task == "capacityStream") {
      uint16_t capacity = 0;
      if (!protocol::parseNumber(data.c_str(), &capacity)) capacity = 0;  // deleted / not set
      gate->onCapacity(capacity);
    } else if (task == "commandStream") {
      if (event == "put" && path == "/") {
        handleCommandJson(data.c_str());  // the whole command (or null)
      } else {
        // Only part of it changed: read the whole command again.
        Database.get(aClient, roomPath(gate->room()) + "/command", onFirebaseResult, false, "commandGet");
      }
    }
  }
}

// ---- Setup / loop ----

static bool firebaseStarted = false;
static bool firebaseReady = false;
static bool wifiUp = false;
static uint32_t lastWifiTryMs = 0;
static uint32_t lastStatusMs = 0;

static void startStreams(size_t room) {
  Database.get(capacityStream, roomPath(room) + "/capacity", onFirebaseResult, true, "capacityStream");
  Database.get(commandStream, roomPath(room) + "/command", onFirebaseResult, true, "commandStream");
}

static void startFirebase() {
  for (WiFiClientSecure* c : {&sslMain, &sslCapacity, &sslCommand}) {
    // Known gap: the server certificate is not verified (as in the library's examples).
    // See mcu/README.md, "Security".
    c->setInsecure();
  }
  initializeApp(aClient, app, getAuth(userAuth), onFirebaseResult, "auth");
  app.getApp<RealtimeDatabase>(Database);
  Database.url(FIREBASE_DATABASE_URL);
  // Streams reconnect by themselves, including after a sign-in that finishes later.
  capacityStream.setSSEFilters("get,put,patch,cancel,auth_revoked");
  commandStream.setSSEFilters("get,put,patch,cancel,auth_revoked");
  startStreams(gate->room());
  firebaseStarted = true;
}

void setup() {
  Serial.begin(LOG_BAUD);
  stm.begin(STM_UART_BAUD, SERIAL_8N1, STM_UART_RX_PIN, STM_UART_TX_PIN);
  prefs.begin("gate", false);
  static bridge::Bridge bridgeInstance(io, kRoomCount, prefs.getUChar("room", 0));
  gate = &bridgeInstance;
  Serial.printf("\npeople counting gate: ESP32 gateway, %u rooms, counting %s (FirebaseClient %s)\n",
                static_cast<unsigned>(kRoomCount), kRooms[gate->room()], FIREBASE_CLIENT_VERSION);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  lastWifiTryMs = millis();
}

void loop() {
  const uint32_t now = millis();

  // 1. STM32 lines first: they must never wait for the network.
  char line[protocol::kMaxLine + 1];
  while (stm.available() > 0) {
    if (stmLines.push(static_cast<char>(stm.read()), line)) {
      if (strncmp(line, "SNS,", 4) != 0) Serial.printf("<< %s\n", line);  // SNS comes every 1 s
      gate->onStmLine(line, now);
    }
  }

  // 2. WiFi (non-blocking reconnect).
  bool wifiNow = WiFi.status() == WL_CONNECTED;
  if (wifiNow != wifiUp) {
    wifiUp = wifiNow;
    if (wifiUp) {
      Serial.printf("WiFi connected, IP %s\n", WiFi.localIP().toString().c_str());
    } else {
      Serial.println("WiFi lost");
    }
  }
  if (!wifiUp && (now - lastWifiTryMs) >= WIFI_RETRY_MS) {
    lastWifiTryMs = now;
    Serial.println("WiFi: retrying");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }

  // 3. Firebase (sign-in, token refresh, queued requests, streams).
  if (wifiUp && !firebaseStarted) startFirebase();
  if (firebaseStarted) {
    app.loop();
    bool ready = wifiUp && app.ready();
    if (ready != firebaseReady) {
      firebaseReady = ready;
      Serial.println(ready ? "Firebase ready" : "Firebase not ready");
      gate->onFirebaseReady(ready, now);
    }
  }

  // 4. Timers in the bridge (lastSeen, command resends, retries).
  gate->tick(now);

  if ((now - lastStatusMs) >= STATUS_LOG_MS) {
    lastStatusMs = now;
    Serial.printf("status: room=%s wifi=%s rssi=%d firebase=%s stm32=%s unsent=%s heap=%u\n", kRooms[gate->room()],
                  wifiUp ? "up" : "down", wifiUp ? WiFi.RSSI() : 0, firebaseReady ? "ready" : "no",
                  gate->stmAlive(now) ? "alive" : "silent", gate->hasUnsentCount() ? "yes" : "no",
                  static_cast<unsigned>(ESP.getFreeHeap()));
  }
}
