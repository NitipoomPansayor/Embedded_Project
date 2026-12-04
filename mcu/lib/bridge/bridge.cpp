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

void Bridge::sendRoom() {
  send(protocol::formatRoom(out_, sizeof out_, room_ + 1));
}

void Bridge::requestRestore() {
  restoreInFlight_ = true;
  io_.readCount(room_);
}

bool Bridge::stmAlive(uint32_t nowMs) const {
  return stmSeen_ && (nowMs - stmLastRxMs_) <= kStmAliveMs;
}

void Bridge::switchToNextRoom() {
  nextQueued_ = false;
  room_ = (room_ + 1) % roomCount_;
  io_.saveRoomIndex(room_);
  io_.switchStreams(room_);
  char text[48];
  snprintf(text, sizeof text, "switched to room %u of %u", static_cast<unsigned>(room_ + 1),
           static_cast<unsigned>(roomCount_));
  io_.log(text);
  // Everything below belonged to the old room.
  haveCapacity_ = false;    // the new room's capacity arrives on its stream
  commandPending_ = false;  // so does its command, if any
  haveSynced_ = false;
  haveSensors_ = false;
  sensorsWritten_ = false;
  lastSeenWritten_ = false;  // mark the new room online right away
  // Load the new room's count into the STM32, exactly like a restore after HELLO.
  restorePending_ = true;
  restoreRetryWaiting_ = false;
  if (firebaseReady_ && !restoreInFlight_) requestRestore();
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
      haveSensors_ = false;
      if (firebaseReady_ && !restoreInFlight_) requestRestore();
      break;

    case StmMessage::Type::Next:
      if (!firebaseReady_) {
        // Can't load the next room's count: stay here (the STM32 times out and keeps counting).
        io_.log("NEXT ignored: Firebase not ready");
      } else if (havePending_) {
        nextQueued_ = true;  // switch as soon as the old room's last count is saved
      } else {
        switchToNextRoom();
      }
      break;

    case StmMessage::Type::Cnt:
      if (restorePending_) {
        io_.log("count ignored: restore not done yet");
        break;
      }
      // CNT,<value>,SET confirms an admin correction: write it and delete `command` together.
      // Sticky until a write carrying it succeeds, even if newer counts arrive meanwhile.
      if (commandPending_ && msg.reason == Reason::Set && msg.count == commandValue_) {
        pendingClearsCommand_ = true;
        commandPending_ = false;
      }
      // A heartbeat only matters if its count differs from what Firebase has (or is about to
      // get). `updatedAt` means "last count change", and the heartbeat already kept stmAlive().
      if (msg.reason == Reason::Sync && !pendingClearsCommand_) {
        bool sameAsPending = havePending_ && pendingCount_ == msg.count;
        bool sameAsFirebase = !havePending_ && haveSynced_ && syncedCount_ == msg.count;
        if (sameAsPending || sameAsFirebase) break;
      }
      havePending_ = true;
      pendingRoom_ = room_;
      pendingCount_ = msg.count;
      pendingReason_ = msg.reason;
      pendingSeq_++;
      flushCount(nowMs);
      break;

    case StmMessage::Type::Sns: {
      if (restorePending_) break;  // the snapshot may still belong to the old room
      bool stateChanged = !sensorsWritten_ || msg.sensors.ldrState != writtenSensors_.ldrState ||
                          msg.sensors.usState != writtenSensors_.usState;
      sensors_ = msg.sensors;
      haveSensors_ = true;
      flushSensors(nowMs, stateChanged);
      break;
    }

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
    // The ESP32 (re)started while the STM32 may already be running: tell it which room it is
    // counting and ask for its count.
    sendRoom();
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
  restoreRetryWaiting_ = false;
  restorePending_ = false;
  haveSynced_ = exists;
  syncedCount_ = count;
  sendRoom();
  // A room without a count yet starts at 0.
  sendSet(exists ? count : 0);
  sendCap();
}

void Bridge::onRestoreFailed(uint32_t nowMs) {
  restoreInFlight_ = false;
  restoreRetryWaiting_ = true;
  restoreFailedMs_ = nowMs;
}

void Bridge::onCountWritten(bool ok, uint32_t nowMs) {
  writeInFlight_ = false;
  if (!ok) {
    writeRetryWaiting_ = true;
    writeFailedMs_ = nowMs;
    return;
  }
  if (pendingRoom_ == room_) {
    haveSynced_ = true;
    syncedCount_ = inFlightCount_;
  }
  if (inFlightClears_) pendingClearsCommand_ = false;
  // Done, unless a newer event arrived while this write was in flight. Compare the event, not
  // the count: 5/IN in flight, then 6/IN and 5/OUT must still write 5/OUT.
  if (havePending_ && pendingSeq_ == inFlightSeq_ && !pendingClearsCommand_) {
    havePending_ = false;
  }
}

void Bridge::flushCount(uint32_t nowMs) {
  if (!havePending_ || !firebaseReady_ || writeInFlight_) return;
  if (writeRetryWaiting_ && (nowMs - writeFailedMs_) < kRetryMs) return;
  writeRetryWaiting_ = false;
  writeInFlight_ = true;
  inFlightCount_ = pendingCount_;
  inFlightSeq_ = pendingSeq_;
  inFlightClears_ = pendingClearsCommand_;
  io_.writeCount(pendingRoom_, pendingCount_, pendingReason_, inFlightClears_);
}

void Bridge::flushSensors(uint32_t nowMs, bool force) {
  if (!haveSensors_ || !firebaseReady_ || restorePending_) return;
  if (!force && sensorsWritten_ && (nowMs - sensorsWrittenMs_) < kSensorsPeriodMs) return;
  sensorsWritten_ = true;
  sensorsWrittenMs_ = nowMs;
  writtenSensors_ = sensors_;
  haveSensors_ = false;  // written; wait for the next snapshot
  io_.writeSensors(room_, sensors_);
}

void Bridge::tick(uint32_t nowMs) {
  if (commandPending_ && (nowMs - commandSentMs_) >= kCommandResendMs) {
    commandSentMs_ = nowMs;
    sendSet(commandValue_);
  }
  if (nextQueued_ && !havePending_ && firebaseReady_) switchToNextRoom();
  if (firebaseReady_ && restorePending_ && !restoreInFlight_ &&
      (!restoreRetryWaiting_ || (nowMs - restoreFailedMs_) >= kRetryMs)) {
    restoreRetryWaiting_ = false;
    requestRestore();
  }
  flushCount(nowMs);
  flushSensors(nowMs, false);
  // lastSeen means "the gate is working", so only while the STM32 is talking to us.
  if (firebaseReady_ && stmAlive(nowMs) && !restorePending_ &&
      (!lastSeenWritten_ || (nowMs - lastSeenMs_) >= kLastSeenPeriodMs)) {
    lastSeenWritten_ = true;
    lastSeenMs_ = nowMs;
    io_.writeLastSeen(room_);
  }
}

}  // namespace bridge
