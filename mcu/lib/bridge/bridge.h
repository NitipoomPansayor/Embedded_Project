#pragma once
// The gateway's decisions, separated from WiFi/Firebase/UART so they can be unit-tested
// (docs/system_architecture.md section 6). main.cpp feeds events in and implements BridgeIO.

#include <cstdint>

#include "protocol.h"

namespace bridge {

constexpr uint32_t kLastSeenPeriodMs = 20000;   // FR-13
constexpr uint32_t kStmAliveMs = 30000;         // STM32 heartbeat is 10 s
constexpr uint32_t kCommandResendMs = 5000;     // resend SET until the STM32 confirms
constexpr uint32_t kRetryMs = 2000;             // retry a failed Firebase read/write

// What the bridge asks the outside world to do.
class BridgeIO {
 public:
  virtual ~BridgeIO() = default;
  virtual void sendToStm(const char* line, size_t len) = 0;
  // Read /rooms/<id>/count; answer with Bridge::onRestoreCount / onRestoreFailed.
  virtual void readCount() = 0;
  // Write count, lastEvent and updatedAt (server time) in one update; if `clearCommand`,
  // delete `command` in the same update. Answer with Bridge::onCountWritten.
  virtual void writeCount(uint16_t count, protocol::Reason reason, bool clearCommand) = 0;
  // Write lastSeen (server time).
  virtual void writeLastSeen() = 0;
  virtual void log(const char* text) = 0;
};

class Bridge {
 public:
  explicit Bridge(BridgeIO& io) : io_(io) {}

  // A complete line from the STM32.
  void onStmLine(const char* line, uint32_t nowMs);
  // Firebase signed in and usable (true) or lost (false).
  void onFirebaseReady(bool ready, uint32_t nowMs);
  // Stream updates for /rooms/<id>/capacity and /rooms/<id>/command.
  void onCapacity(uint16_t capacity);
  void onCommand(bool present, uint16_t value, uint32_t nowMs);
  // Results of BridgeIO calls.
  void onRestoreCount(bool exists, uint16_t count);
  void onRestoreFailed(uint32_t nowMs);
  void onCountWritten(bool ok, uint32_t nowMs);
  // Call every loop pass.
  void tick(uint32_t nowMs);

  bool stmAlive(uint32_t nowMs) const;
  bool restorePending() const { return restorePending_; }
  bool hasUnsentCount() const { return havePending_; }

 private:
  void send(size_t len);
  void sendSet(uint16_t value);
  void sendCap();
  void requestRestore();
  void flushCount(uint32_t nowMs);

  BridgeIO& io_;
  char out_[protocol::kMaxLine + 2] = {};

  bool firebaseReady_ = false;
  bool bootSyncDone_ = false;

  bool stmSeen_ = false;
  uint32_t stmLastRxMs_ = 0;

  bool restorePending_ = false;    // HELLO received, SET not sent yet
  bool restoreInFlight_ = false;
  // Retry waits use "failed at" + elapsed time (unsigned, wrap-safe), never absolute deadlines.
  bool restoreRetryWaiting_ = false;
  uint32_t restoreFailedMs_ = 0;

  bool haveCapacity_ = false;
  uint16_t capacity_ = 0;

  bool commandPending_ = false;
  uint16_t commandValue_ = 0;
  uint32_t commandSentMs_ = 0;

  // Latest count not yet confirmed written to Firebase (only the newest matters).
  bool havePending_ = false;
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

  // The count Firebase is known to hold (last successful write, or the restored value), so an
  // unchanged heartbeat (CNT,<n>,SYNC) doesn't rewrite lastEvent/updatedAt every 10 s.
  bool haveSynced_ = false;
  uint16_t syncedCount_ = 0;

  bool lastSeenWritten_ = false;
  uint32_t lastSeenMs_ = 0;
};

}  // namespace bridge
