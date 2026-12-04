#include "bridge.h"

#include <cstdio>

namespace bridge {

using protocol::Reason;
using protocol::StmMessage;

void Bridge::send(size_t len) {
  if (len > 0) io_.sendToStm(out_, len);
}

void Bridge::sendSet(uint16_t value) {
  send(protocol::formatSet(out_, sizeof out_, value));
}

void Bridge::sendCap() {
  if (haveCapacity_) send(protocol::formatCap(out_, sizeof out_, capacity_));
}

void Bridge::requestRestore() {
  restoreInFlight_ = true;
  io_.readCount();
}

bool Bridge::stmAlive(uint32_t nowMs) const {
  return stmSeen_ && (nowMs - stmLastRxMs_) <= kStmAliveMs;
}

void Bridge::onStmLine(const char* line, uint32_t nowMs) {
  StmMessage msg;
  if (!protocol::parseStm(line, &msg)) {
    io_.log("STM32 line ignored (unknown)");
    return;
  }
  stmSeen_ = true;
  stmLastRxMs_ = nowMs;

  switch (msg.type) {
    case StmMessage::Type::Hello:
      // The STM32 just booted and waits for its count. Until we answer, its counts start from 0
      // and must not overwrite the real count in Firebase.
      restorePending_ = true;
      havePending_ = false;
      if (firebaseReady_ && !restoreInFlight_) requestRestore();
      break;

    case StmMessage::Type::Cnt:
      if (restorePending_) {
        io_.log("count ignored: restore after STM32 boot not done yet");
        break;
      }
      havePending_ = true;
      pendingCount_ = msg.count;
      pendingReason_ = msg.reason;
      // CNT,<value>,SET confirms an admin correction: write it and delete `command` together.
      // Sticky until a write carrying it succeeds, even if newer counts arrive meanwhile.
      if (commandPending_ && msg.reason == Reason::Set && msg.count == commandValue_) {
        pendingClearsCommand_ = true;
        commandPending_ = false;
      }
      flushCount(nowMs);
      break;

    case StmMessage::Type::Err: {
      char text[40];
      snprintf(text, sizeof text, "STM32 sensor fault: ERR,%s", protocol::errName(msg.err));
      io_.log(text);
      break;
    }
  }
}

void Bridge::onFirebaseReady(bool ready, uint32_t nowMs) {
  firebaseReady_ = ready;
  if (!ready) {
    restoreInFlight_ = false;
    writeInFlight_ = false;
    return;
  }
  if (restorePending_) {
    requestRestore();
  } else if (!bootSyncDone_) {
    // The ESP32 (re)started while the STM32 may already be running: ask for its count.
    sendCap();
    send(protocol::formatGet(out_, sizeof out_));
  }
  bootSyncDone_ = true;
  flushCount(nowMs);
}

void Bridge::onCapacity(uint16_t capacity) {
  haveCapacity_ = true;
  capacity_ = capacity;
  sendCap();
}

void Bridge::onCommand(bool present, uint16_t value, uint32_t nowMs) {
  if (!present) {
    commandPending_ = false;
    return;
  }
  commandPending_ = true;
  commandValue_ = value;
  commandSentMs_ = nowMs;
  sendSet(value);
}

void Bridge::onRestoreCount(bool exists, uint16_t count) {
  restoreInFlight_ = false;
  restorePending_ = false;
  // A room without a count yet starts at 0.
  sendSet(exists ? count : 0);
  sendCap();
}

void Bridge::onRestoreFailed(uint32_t nowMs) {
  restoreInFlight_ = false;
  restoreRetryAtMs_ = nowMs + kRetryMs;
}

void Bridge::onCountWritten(bool ok, uint32_t nowMs) {
  writeInFlight_ = false;
  if (!ok) {
    writeRetryAtMs_ = nowMs + kRetryMs;
    return;
  }
  if (inFlightClears_) pendingClearsCommand_ = false;
  // Done, unless a newer count arrived while this write was in flight.
  if (havePending_ && pendingCount_ == inFlightCount_ && !pendingClearsCommand_) {
    havePending_ = false;
  }
}

void Bridge::flushCount(uint32_t nowMs) {
  if (!havePending_ || !firebaseReady_ || writeInFlight_) return;
  if (static_cast<int32_t>(nowMs - writeRetryAtMs_) < 0) return;
  writeInFlight_ = true;
  inFlightCount_ = pendingCount_;
  inFlightClears_ = pendingClearsCommand_;
  io_.writeCount(pendingCount_, pendingReason_, inFlightClears_);
}

void Bridge::tick(uint32_t nowMs) {
  if (commandPending_ && (nowMs - commandSentMs_) >= kCommandResendMs) {
    commandSentMs_ = nowMs;
    sendSet(commandValue_);
  }
  if (firebaseReady_ && restorePending_ && !restoreInFlight_ &&
      static_cast<int32_t>(nowMs - restoreRetryAtMs_) >= 0) {
    requestRestore();
  }
  flushCount(nowMs);
  // lastSeen means "the gate is working", so only while the STM32 is talking to us.
  if (firebaseReady_ && stmAlive(nowMs) &&
      (!lastSeenWritten_ || (nowMs - lastSeenMs_) >= kLastSeenPeriodMs)) {
    lastSeenWritten_ = true;
    lastSeenMs_ = nowMs;
    io_.writeLastSeen();
  }
}

}  // namespace bridge
