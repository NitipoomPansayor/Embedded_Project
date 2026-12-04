#include <unity.h>

#include <string>
#include <vector>

#include "bridge.h"

using bridge::Bridge;
using protocol::Reason;

// Records everything the bridge asks for.
struct FakeIO : bridge::BridgeIO {
  std::vector<std::string> sent;  // lines to the STM32, without \n
  int reads = 0;
  struct Write { uint16_t count; Reason reason; bool clearCommand; };
  std::vector<Write> writes;
  int lastSeen = 0;

  void sendToStm(const char* line, size_t len) override {
    sent.emplace_back(line, len > 0 && line[len - 1] == '\n' ? len - 1 : len);
  }
  void readCount() override { reads++; }
  void writeCount(uint16_t c, Reason r, bool clear) override { writes.push_back({c, r, clear}); }
  void writeLastSeen() override { lastSeen++; }
  void log(const char*) override {}

  std::string last() const { return sent.empty() ? "" : sent.back(); }
};

void setUp() {}
void tearDown() {}

void test_counts_are_written() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  b.onStmLine("CNT,5,IN", 100);
  TEST_ASSERT_EQUAL(1, io.writes.size());
  TEST_ASSERT_EQUAL(5, io.writes[0].count);
  TEST_ASSERT_TRUE(io.writes[0].reason == Reason::In);
  TEST_ASSERT_FALSE(io.writes[0].clearCommand);
  b.onCountWritten(true, 200);
  TEST_ASSERT_FALSE(b.hasUnsentCount());
}

void test_esp32_boot_asks_running_stm32() {
  FakeIO io;
  Bridge b(io);
  b.onCapacity(30);  // may arrive before or after ready; sent either way
  b.onFirebaseReady(true, 0);
  TEST_ASSERT_EQUAL_STRING("GET", io.last().c_str());
  TEST_ASSERT_EQUAL_STRING("CAP,30", io.sent[io.sent.size() - 2].c_str());
}

void test_hello_restores_count_from_firebase() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  io.sent.clear();
  b.onCapacity(3);
  b.onStmLine("HELLO", 1000);
  TEST_ASSERT_EQUAL(1, io.reads);
  TEST_ASSERT_TRUE(b.restorePending());
  b.onStmLine("HELLO", 2000);  // repeated HELLO while the read is in flight: no second read
  TEST_ASSERT_EQUAL(1, io.reads);
  b.onRestoreCount(true, 4);
  TEST_ASSERT_FALSE(b.restorePending());
  TEST_ASSERT_EQUAL_STRING("SET,4", io.sent[io.sent.size() - 2].c_str());
  TEST_ASSERT_EQUAL_STRING("CAP,3", io.last().c_str());  // the rebooted STM32 lost its capacity too
}

void test_hello_before_firebase_is_answered_later() {
  // Both boards power up together: WiFi + sign-in take longer than the STM32's HELLO window.
  FakeIO io;
  Bridge b(io);
  b.onStmLine("HELLO", 1000);
  TEST_ASSERT_EQUAL(0, io.reads);
  b.onStmLine("CNT,0,SYNC", 7000);  // STM32 gave up waiting and started at 0
  b.onFirebaseReady(true, 9000);
  TEST_ASSERT_EQUAL(1, io.reads);
  TEST_ASSERT_EQUAL(0, io.writes.size());  // the 0 must not overwrite the real count
  b.onRestoreCount(true, 12);
  TEST_ASSERT_EQUAL_STRING("SET,12", io.sent.front().c_str());
  b.onStmLine("CNT,12,SET", 9500);  // STM32 confirms; normal from here
  TEST_ASSERT_EQUAL(1, io.writes.size());
  TEST_ASSERT_EQUAL(12, io.writes[0].count);
}

void test_restore_of_new_room_starts_at_zero() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  b.onStmLine("HELLO", 10);
  b.onRestoreCount(false, 0);
  TEST_ASSERT_EQUAL_STRING("SET,0", io.last().c_str());
}

void test_restore_read_failure_is_retried() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  b.onStmLine("HELLO", 100);
  b.onRestoreFailed(200);
  b.tick(1000);
  TEST_ASSERT_EQUAL(1, io.reads);  // waits kRetryMs
  b.tick(2300);
  TEST_ASSERT_EQUAL(2, io.reads);
}

void test_admin_command_round_trip() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  b.onCommand(true, 7, 1000);
  TEST_ASSERT_EQUAL_STRING("SET,7", io.last().c_str());
  b.tick(3000);
  TEST_ASSERT_EQUAL(2, io.sent.size());  // GET (boot) + SET,7: no resend before 5 s
  b.tick(6100);  // no confirmation after 5 s: send again
  TEST_ASSERT_EQUAL_STRING("SET,7", io.last().c_str());
  size_t sentBefore = io.sent.size();
  b.onStmLine("CNT,7,SET", 6200);
  TEST_ASSERT_EQUAL(1, io.writes.size());
  TEST_ASSERT_TRUE(io.writes[0].clearCommand);  // count + delete command in one update
  b.tick(20000);
  TEST_ASSERT_EQUAL(sentBefore, io.sent.size());  // no more resends
}

void test_command_clear_survives_failed_write() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  b.onCommand(true, 2, 0);
  b.onStmLine("CNT,2,SET", 100);
  b.onCountWritten(false, 150);   // network hiccup
  b.onStmLine("CNT,3,IN", 160);   // someone walks in before the retry
  b.tick(2200);
  TEST_ASSERT_EQUAL(2, io.writes.size());
  TEST_ASSERT_EQUAL(3, io.writes[1].count);
  TEST_ASSERT_TRUE(io.writes[1].clearCommand);  // still deletes `command`
  b.onCountWritten(true, 2300);
  TEST_ASSERT_FALSE(b.hasUnsentCount());
}

void test_offline_keeps_latest_count() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  b.onFirebaseReady(false, 100);   // WiFi drops
  b.onStmLine("CNT,1,IN", 200);
  b.onStmLine("CNT,2,IN", 300);
  b.onStmLine("CNT,1,OUT", 400);
  TEST_ASSERT_EQUAL(0, io.writes.size());
  TEST_ASSERT_TRUE(b.hasUnsentCount());
  b.onFirebaseReady(true, 5000);   // back online: only the latest count is written
  TEST_ASSERT_EQUAL(1, io.writes.size());
  TEST_ASSERT_EQUAL(1, io.writes[0].count);
  TEST_ASSERT_TRUE(io.writes[0].reason == Reason::Out);
}

void test_newer_count_during_write_is_sent_next() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  b.onStmLine("CNT,1,IN", 100);
  b.onStmLine("CNT,2,IN", 150);  // write of 1 still in flight
  TEST_ASSERT_EQUAL(1, io.writes.size());
  b.onCountWritten(true, 200);
  TEST_ASSERT_TRUE(b.hasUnsentCount());
  b.tick(210);
  TEST_ASSERT_EQUAL(2, io.writes.size());
  TEST_ASSERT_EQUAL(2, io.writes[1].count);
}

void test_last_seen_only_while_stm32_alive() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  b.tick(1000);
  TEST_ASSERT_EQUAL(0, io.lastSeen);       // STM32 never heard from
  b.onStmLine("CNT,0,SYNC", 2000);
  b.tick(2000);
  TEST_ASSERT_EQUAL(1, io.lastSeen);
  b.tick(21000);
  TEST_ASSERT_EQUAL(1, io.lastSeen);       // < 20 s since the last write
  b.tick(22000);
  TEST_ASSERT_EQUAL(2, io.lastSeen);
  b.tick(42000);                           // 40 s without a line from the STM32
  TEST_ASSERT_EQUAL(2, io.lastSeen);       // -> website shows Offline
  TEST_ASSERT_FALSE(b.stmAlive(42000));
}

void test_unknown_lines_change_nothing() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  b.onStmLine("garbage", 100);
  b.tick(100);
  TEST_ASSERT_EQUAL(0, io.writes.size());
  TEST_ASSERT_EQUAL(0, io.lastSeen);  // junk doesn't prove the STM32 is alive
}

// Review #1: the STM32's 10 s heartbeat must not rewrite lastEvent/updatedAt when nothing changed.
void test_unchanged_heartbeat_is_not_written() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  b.onStmLine("CNT,5,IN", 100);
  b.onCountWritten(true, 150);
  b.onStmLine("CNT,5,SYNC", 10100);
  b.tick(10100);
  b.onStmLine("CNT,5,SYNC", 20100);
  b.tick(20100);
  TEST_ASSERT_EQUAL(1, io.writes.size());  // only the IN
  TEST_ASSERT_TRUE(b.stmAlive(20100));     // the heartbeat still proves the STM32 is alive
  b.onStmLine("CNT,6,SYNC", 30100);        // a heartbeat with a different count is a change
  TEST_ASSERT_EQUAL(2, io.writes.size());
  TEST_ASSERT_EQUAL(6, io.writes[1].count);
}

void test_first_heartbeat_after_esp32_boot_is_written() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);            // sends GET
  b.onStmLine("CNT,3,SYNC", 100);        // reply: we don't know what Firebase has, so write it
  TEST_ASSERT_EQUAL(1, io.writes.size());
}

void test_heartbeat_after_restore_is_not_written() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  b.onStmLine("HELLO", 100);
  b.onRestoreCount(true, 4);             // Firebase already has 4
  b.onStmLine("CNT,4,SET", 200);
  size_t afterSet = io.writes.size();
  b.onCountWritten(true, 250);
  b.onStmLine("CNT,4,SYNC", 10200);
  TEST_ASSERT_EQUAL(afterSet, io.writes.size());
}

// Review #2: a newer event with the same count value must not be dropped by an older write's ack.
void test_same_count_newer_event_is_not_dropped() {
  FakeIO io;
  Bridge b(io);
  b.onFirebaseReady(true, 0);
  b.onStmLine("CNT,5,IN", 100);   // write of 5/IN in flight
  b.onStmLine("CNT,6,IN", 120);
  b.onStmLine("CNT,5,OUT", 140);  // back to 5, but a different event
  b.onCountWritten(true, 200);    // ack for 5/IN
  TEST_ASSERT_TRUE(b.hasUnsentCount());
  b.tick(210);
  TEST_ASSERT_EQUAL(2, io.writes.size());
  TEST_ASSERT_EQUAL(5, io.writes[1].count);
  TEST_ASSERT_TRUE(io.writes[1].reason == Reason::Out);
}

// Review #4: millis() past 2^31 (24.8 days) must not stall writes or restores.
void test_works_after_24_days_uptime() {
  FakeIO io;
  Bridge b(io);
  const uint32_t t = 0x80000100u;
  b.onFirebaseReady(true, t);
  b.onStmLine("CNT,1,IN", t + 100);
  TEST_ASSERT_EQUAL(1, io.writes.size());
  b.onCountWritten(false, t + 200);       // a failed write is still retried after kRetryMs
  b.tick(t + 300);
  TEST_ASSERT_EQUAL(1, io.writes.size());
  b.tick(t + 200 + bridge::kRetryMs);
  TEST_ASSERT_EQUAL(2, io.writes.size());
  b.onStmLine("HELLO", t + 3000);
  b.onRestoreFailed(t + 3100);
  b.tick(t + 3200);
  TEST_ASSERT_EQUAL(1, io.reads);
  b.tick(t + 3100 + bridge::kRetryMs);
  TEST_ASSERT_EQUAL(2, io.reads);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_counts_are_written);
  RUN_TEST(test_esp32_boot_asks_running_stm32);
  RUN_TEST(test_hello_restores_count_from_firebase);
  RUN_TEST(test_hello_before_firebase_is_answered_later);
  RUN_TEST(test_restore_of_new_room_starts_at_zero);
  RUN_TEST(test_restore_read_failure_is_retried);
  RUN_TEST(test_admin_command_round_trip);
  RUN_TEST(test_command_clear_survives_failed_write);
  RUN_TEST(test_offline_keeps_latest_count);
  RUN_TEST(test_newer_count_during_write_is_sent_next);
  RUN_TEST(test_last_seen_only_while_stm32_alive);
  RUN_TEST(test_unknown_lines_change_nothing);
  RUN_TEST(test_unchanged_heartbeat_is_not_written);
  RUN_TEST(test_first_heartbeat_after_esp32_boot_is_written);
  RUN_TEST(test_heartbeat_after_restore_is_not_written);
  RUN_TEST(test_same_count_newer_event_is_not_dropped);
  RUN_TEST(test_works_after_24_days_uptime);
  return UNITY_END();
}
