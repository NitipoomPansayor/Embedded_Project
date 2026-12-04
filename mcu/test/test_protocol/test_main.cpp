#include <unity.h>

#include <cstring>

#include "protocol.h"

using namespace protocol;

void setUp() {}
void tearDown() {}

static int feed(LineAssembler& a, const char* s, char last[kMaxLine + 1]) {
  int lines = 0;
  char line[kMaxLine + 1];
  for (; *s; s++) {
    if (a.push(*s, line)) {
      lines++;
      strcpy(last, line);
    }
  }
  return lines;
}

void test_assembler() {
  LineAssembler a;
  char last[kMaxLine + 1] = "";
  TEST_ASSERT_EQUAL(1, feed(a, "CNT,5,IN\r\n", last));
  TEST_ASSERT_EQUAL_STRING("CNT,5,IN", last);
  TEST_ASSERT_EQUAL(0, feed(a, "HEL", last));
  TEST_ASSERT_EQUAL(1, feed(a, "LO\n", last));
  TEST_ASSERT_EQUAL_STRING("HELLO", last);
  TEST_ASSERT_EQUAL(0, feed(a, "\n\r\n", last));
  TEST_ASSERT_EQUAL(0, feed(a, "CNT,1234567890123456789012345678901\n", last));  // 33 chars
  TEST_ASSERT_EQUAL(1, feed(a, "GET\n", last));
}

void test_parse_stm_valid() {
  StmMessage m;
  TEST_ASSERT_TRUE(parseStm("HELLO", &m));
  TEST_ASSERT_TRUE(m.type == StmMessage::Type::Hello);
  TEST_ASSERT_TRUE(parseStm("CNT,5,IN", &m));
  TEST_ASSERT_TRUE(m.type == StmMessage::Type::Cnt);
  TEST_ASSERT_EQUAL(5, m.count);
  TEST_ASSERT_TRUE(m.reason == Reason::In);
  TEST_ASSERT_TRUE(parseStm("CNT,0,BTN", &m));
  TEST_ASSERT_TRUE(m.reason == Reason::Btn);
  TEST_ASSERT_TRUE(parseStm("CNT,10000,SYNC", &m));
  TEST_ASSERT_EQUAL(10000, m.count);
  TEST_ASSERT_TRUE(parseStm("CNT,4,SET", &m));
  TEST_ASSERT_TRUE(m.reason == Reason::Set);
  TEST_ASSERT_TRUE(parseStm("CNT,3,OUT", &m));
  TEST_ASSERT_TRUE(m.reason == Reason::Out);
  TEST_ASSERT_TRUE(parseStm("ERR,BEAM", &m));
  TEST_ASSERT_TRUE(m.type == StmMessage::Type::Err && m.err == ErrCode::Beam);
  TEST_ASSERT_TRUE(parseStm("ERR,US", &m));
  TEST_ASSERT_TRUE(m.err == ErrCode::Us);
}

void test_parse_stm_rejects_junk() {
  const char* bad[] = {"", "HELLO ", "hello", "CNT", "CNT,", "CNT,5", "CNT,5,", "CNT,,IN",
                       "CNT,-1,IN", "CNT,10001,IN", "CNT,5,JUMP", "CNT,5,in", "CNT,5,IN,1",
                       "CNT,1.5,IN", "ERR", "ERR,", "ERR,X", "SET,4", "GET"};
  StmMessage m;
  for (const char* line : bad) {
    TEST_ASSERT_FALSE_MESSAGE(parseStm(line, &m), line);
  }
}

void test_format() {
  char out[40];
  TEST_ASSERT_EQUAL(6, formatSet(out, sizeof out, 4));
  TEST_ASSERT_EQUAL_STRING("SET,4\n", out);
  formatCap(out, sizeof out, 30);
  TEST_ASSERT_EQUAL_STRING("CAP,30\n", out);
  TEST_ASSERT_EQUAL(4, formatGet(out, sizeof out));
  TEST_ASSERT_EQUAL_STRING("GET\n", out);
  char tiny[4];
  TEST_ASSERT_EQUAL(0, formatSet(tiny, sizeof tiny, 1234));  // doesn't fit: nothing to send
}

void test_command_json() {
  uint16_t v = 99;
  TEST_ASSERT_TRUE(parseCommandJson("{\"type\":\"setCount\",\"value\":4}", &v));
  TEST_ASSERT_EQUAL(4, v);
  TEST_ASSERT_TRUE(parseCommandJson("{\"value\": 0, \"type\": \"setCount\"}", &v));  // any key order
  TEST_ASSERT_EQUAL(0, v);
  TEST_ASSERT_FALSE(parseCommandJson("null", &v));
  TEST_ASSERT_FALSE(parseCommandJson("", &v));
  TEST_ASSERT_FALSE(parseCommandJson(nullptr, &v));
  TEST_ASSERT_FALSE(parseCommandJson("{\"type\":\"reboot\",\"value\":4}", &v));
  TEST_ASSERT_FALSE(parseCommandJson("{\"type\":\"setCount\"}", &v));
  TEST_ASSERT_FALSE(parseCommandJson("{\"type\":\"setCount\",\"value\":-1}", &v));
  TEST_ASSERT_FALSE(parseCommandJson("{\"type\":\"setCount\",\"value\":4.5}", &v));
  TEST_ASSERT_FALSE(parseCommandJson("{\"type\":\"setCount\",\"value\":10001}", &v));
  TEST_ASSERT_FALSE(parseCommandJson("{\"type\":\"setCount\",\"value\":\"4\"}", &v));
  // Review #5: pretty-printed JSON with a tab after the value
  TEST_ASSERT_TRUE(parseCommandJson("{\n\t\"type\": \"setCount\",\n\t\"value\": 9\t\n}", &v));
  TEST_ASSERT_EQUAL(9, v);
}

void test_parse_number() {
  uint16_t v = 99;
  TEST_ASSERT_TRUE(parseNumber("12", &v));
  TEST_ASSERT_EQUAL(12, v);
  TEST_ASSERT_TRUE(parseNumber("0", &v));
  TEST_ASSERT_EQUAL(0, v);
  TEST_ASSERT_TRUE(parseNumber(" 30\r\n", &v));
  TEST_ASSERT_EQUAL(30, v);
  TEST_ASSERT_TRUE(parseNumber("\"7\"", &v));
  TEST_ASSERT_EQUAL(7, v);
  const char* bad[] = {"null", "", "-1", "2.5", "abc", "10001", "1e3", "12x"};
  for (const char* s : bad) TEST_ASSERT_FALSE_MESSAGE(parseNumber(s, &v), s);
  TEST_ASSERT_FALSE(parseNumber(nullptr, &v));
}

// Review #3: only "null" means "new room"; anything unexpected is a failed read, never SET,0.
void test_restore_value() {
  uint16_t c = 99;
  TEST_ASSERT_TRUE(parseRestoreValue("12", &c) == RestoreValue::Count);
  TEST_ASSERT_EQUAL(12, c);
  TEST_ASSERT_TRUE(parseRestoreValue("0", &c) == RestoreValue::Count);
  TEST_ASSERT_EQUAL(0, c);
  TEST_ASSERT_TRUE(parseRestoreValue("null", &c) == RestoreValue::Missing);
  TEST_ASSERT_TRUE(parseRestoreValue(" null\r\n", &c) == RestoreValue::Missing);
  const char* bad[] = {"", "nullx", "abc", "-1", "2.5", "10001", "{\"error\":\"x\"}", "<html>"};
  for (const char* s : bad) TEST_ASSERT_TRUE_MESSAGE(parseRestoreValue(s, &c) == RestoreValue::Invalid, s);
  TEST_ASSERT_TRUE(parseRestoreValue(nullptr, &c) == RestoreValue::Invalid);
}

void test_next_sns_room() {
  StmMessage m;
  TEST_ASSERT_TRUE(parseStm("NEXT", &m));
  TEST_ASSERT_TRUE(m.type == StmMessage::Type::Next);
  TEST_ASSERT_TRUE(parseStm("SNS,3000,C,30,C", &m));
  TEST_ASSERT_TRUE(m.type == StmMessage::Type::Sns);
  TEST_ASSERT_EQUAL(3000, m.sensors.ldr);
  TEST_ASSERT_EQUAL('C', m.sensors.ldrState);
  TEST_ASSERT_EQUAL(30, m.sensors.cm);
  TEST_ASSERT_EQUAL('C', m.sensors.usState);
  TEST_ASSERT_TRUE(parseStm("SNS,70,B,-1,E", &m));
  TEST_ASSERT_EQUAL(-1, m.sensors.cm);
  TEST_ASSERT_EQUAL('E', m.sensors.usState);
  TEST_ASSERT_TRUE(parseStm("SNS,4095,M,999,B", &m));
  const char* bad[] = {"NEXT,1", "SNS", "SNS,3000,C,30", "SNS,4096,C,30,C", "SNS,3000,X,30,C",
                       "SNS,3000,C,30,M", "SNS,3000,C,-2,C", "SNS,3000,C,1000,C", "SNS,3000,C,30,C,",
                       "SNS,3000,CC,30,C", "SNS,,C,30,C"};
  for (const char* s : bad) TEST_ASSERT_FALSE_MESSAGE(parseStm(s, &m), s);
  char out[16];
  TEST_ASSERT_EQUAL(7, formatRoom(out, sizeof out, 2));
  TEST_ASSERT_EQUAL_STRING("ROOM,2\n", out);
  TEST_ASSERT_EQUAL(0, formatRoom(out, sizeof out, 0));
  TEST_ASSERT_EQUAL(0, formatRoom(out, sizeof out, 10));
  TEST_ASSERT_EQUAL_STRING("blocked", sensorStateName('B'));
  TEST_ASSERT_EQUAL_STRING("noecho", sensorStateName('E'));
  TEST_ASSERT_EQUAL_STRING("misaligned", sensorStateName('M'));
  TEST_ASSERT_EQUAL_STRING("clear", sensorStateName('C'));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_assembler);
  RUN_TEST(test_parse_stm_valid);
  RUN_TEST(test_parse_stm_rejects_junk);
  RUN_TEST(test_format);
  RUN_TEST(test_command_json);
  RUN_TEST(test_parse_number);
  RUN_TEST(test_restore_value);
  RUN_TEST(test_next_sns_room);
  return UNITY_END();
}
