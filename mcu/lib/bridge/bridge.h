#pragma once
// The gateway's decisions, separated from WiFi/Firebase/UART so they can be unit-tested
// (docs/system_architecture.md section 6). main.cpp feeds events in and implements BridgeIO.
//
// One gate can count several rooms, one at a time: the ESP32 holds the room list, B1 on the
// STM32 sends NEXT, and the bridge moves to the next room (restores its count, moves the streams).
// Rooms are referred to by their index in that list.

#include <cstddef>
#include <cstdint>

#include "protocol.h"

namespace bridge {

constexpr uint32_t kLastSeenPeriodMs = 20000;   // FR-13
constexpr uint32_t kStmAliveMs = 30000;         // STM32 heartbeat is 10 s
constexpr uint32_t kCommandResendMs = 5000;     // resend SET until the STM32 confirms
constexpr uint32_t kRetryMs = 2000;             // retry a failed Firebase read/write
constexpr uint32_t kSensorsPeriodMs = 1000;     // sensor snapshot to Firebase at most this often
constexpr size_t kMaxRooms = 9;                 // ROOM,<k> is one digit

// What the bridge asks the outside world to do. `room` is an index into the room list.
class BridgeIO {
 public:
  virtual ~BridgeIO() = default;
  virtual void sendToStm(const char* line, size_t len) = 0;
  // Read rooms/<room>/count; answer with Bridge::onRestoreCount / onRestoreFailed.
  virtual void readCount(size_t room) = 0;
  // Write count, lastEvent and updatedAt (server time) in one update; if `clearCommand`,
  // delete `command` in the same update. Answer with Bridge::onCountWritten.
  virtual void writeCount(size_t room, uint16_t count, protocol::Reason reason, bool clearCommand) = 0;
  // Write lastSeen (server time).
  virtual void writeLastSeen(size_t room) = 0;
  // Write rooms/<room>/sensors (fire and forget: the next snapshot replaces it anyway).
  virtual void writeSensors(size_t room, const protocol::Sensors& sensors) = 0;
  // Stop the capacity/command streams of the old room and start them on `room`.
  virtual void switchStreams(size_t room) = 0;
  // Remember the active room across ESP32 reboots.
  virtual void saveRoomIndex(size_t room) = 0;
  virtual void log(const char* text) = 0;
};

class Bridge {
 public:
  // `roomCount` rooms (1..kMaxRooms), starting on `startRoom` (e.g. restored from flash).
  Bridge(BridgeIO& io, size_t roomCount, size_t startRoom = 0)
      : io_(io),
        roomCount_(roomCount < 1 ? 1 : (roomCount > kMaxRooms ? kMaxRooms : roomCount)),
        room_(startRoom < roomCount_ ? startRoom : 0) {}

  // A complete line from the STM32.
  void onStmLine(const char* line, uint32_t nowMs);
  // Firebase signed in and usable (true) or lost (false).
  void onFirebaseReady(bool ready, uint32_t nowMs);
  // Stream updates for the active room's capacity and command.
  void onCapacity(uint16_t capacity);
  void onCommand(bool present, uint16_t value, uint32_t nowMs);
  // Results of BridgeIO calls.
  void onRestoreCount(bool exists, uint16_t count);
  void onRestoreFailed(uint32_t nowMs);
  void onCountWritten(bool ok, uint32_t nowMs);
  // Call every loop pass.
  void tick(uint32_t nowMs);

  size_t room() const { return room_; }
  bool stmAlive(uint32_t nowMs) const;
  bool restorePending() const { return restorePending_; }
  bool hasUnsentCount() const { return havePending_; }

 private:
  void send(size_t len);
  void sendSet(uint16_t value);
  void sendCap();
  void sendRoom();
  void requestRestore();
  void flushCount(uint32_t nowMs);
  void flushSensors(uint32_t nowMs, bool force);
  void switchToNextRoom();

  BridgeIO& io_;
  char out_[protocol::kMaxLine + 2] = {};
  const size_t roomCount_;
  size_t room_;

  bool firebaseReady_ = false;
  bool bootSyncDone_ = false;

  bool stmSeen_ = false;
  uint32_t stmLastRxMs_ = 0;

  bool restorePending_ = false;    // HELLO or NEXT received, SET for the active room not sent yet
  bool restoreInFlight_ = false;
  // Retry waits use "failed at" + elapsed time (unsigned, wrap-safe), never absolute deadlines.
  bool restoreRetryWaiting_ = false;
  uint32_t restoreFailedMs_ = 0;

  // NEXT waits until the old room's last count is saved, so it can't be lost in the switch.
  bool nextQueued_ = false;

  bool haveCapacity_ = false;
  uint16_t capacity_ = 0;

  bool commandPending_ = false;
  uint16_t commandValue_ = 0;
  uint32_t commandSentMs_ = 0;

  // Latest count not yet confirmed written to Firebase (only the newest matters).
  bool havePending_ = false;
  size_t pendingRoom_ = 0;
  uint16_t pendingCount_ = 0;
  protocol::Reason pendingReason_ = protocol::Reason::Sync;
  uint32_t pendingSeq_ = 0;        // +1 for every CNT taken: identifies the exact event
  bool pendingClearsCommand_ = false;
  bool writeInFlight_ = false;
  uint16_t inFlightCount_ = 0;
  uint32_t inFlightSeq_ = 0;
  bool inFlightClears_ = false;
  bool writeRetryWaiting_ = false;
  uint32_t writeFailedMs_ = 0;

  // The count Firebase is known to hold for the active room (last successful write, or the
  // restored value), so an unchanged heartbeat (CNT,<n>,SYNC) doesn't rewrite lastEvent/updatedAt.
  bool haveSynced_ = false;
  uint16_t syncedCount_ = 0;

  bool lastSeenWritten_ = false;
  uint32_t lastSeenMs_ = 0;

  // Latest sensor snapshot, written at most every kSensorsPeriodMs or at once on a state change.
  bool haveSensors_ = false;
  protocol::Sensors sensors_;
  bool sensorsWritten_ = false;
  protocol::Sensors writtenSensors_;
  uint32_t sensorsWrittenMs_ = 0;
};

}  // namespace bridge
