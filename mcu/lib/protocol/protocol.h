#pragma once
// STM32 <-> ESP32 line protocol, ESP32 side (docs/system_architecture.md section 5).
// ASCII lines ending in \n, \r ignored, at most 32 characters, unknown lines ignored.
// Pure C++ (no Arduino), unit-tested with `pio test -e native`.

#include <cstddef>
#include <cstdint>

namespace protocol {

constexpr size_t kMaxLine = 32;
constexpr uint16_t kValueMax = 10000;

// Bytes -> lines.
class LineAssembler {
 public:
  // Feed one byte. Returns true when `line` holds a complete, non-empty line.
  bool push(char ch, char line[kMaxLine + 1]);

 private:
  char buf_[kMaxLine + 1] = {};
  size_t len_ = 0;
  bool overflow_ = false;
};

enum class Reason : uint8_t { In, Out, Set, Btn, Sync };
enum class ErrCode : uint8_t { Beam, Us };

// Sensor snapshot from SNS,<ldr>,<l>,<cm>,<u>. States: 'C' clear, 'B' blocked,
// 'M' misaligned (beam only), 'E' no echo (ultrasonic only).
struct Sensors {
  uint16_t ldr = 0;
  char ldrState = 'C';
  int16_t cm = -1;  // -1 = no echo
  char usState = 'C';
};

struct StmMessage {
  enum class Type : uint8_t { Hello, Cnt, Err, Next, Sns } type;
  uint16_t count = 0;        // Cnt
  Reason reason = Reason::Sync;  // Cnt
  ErrCode err = ErrCode::Beam;   // Err
  Sensors sensors;               // Sns
};

// "clear" / "blocked" / "misaligned" / "noecho" as written to Firebase rooms/<id>/sensors.
const char* sensorStateName(char state);

// STM32 -> ESP32: HELLO, CNT,<n>,<reason>, ERR,<code>. False for anything else.
bool parseStm(const char* line, StmMessage* msg);

// ESP32 -> STM32. Each ends with \n; returns the length (0 if it doesn't fit).
size_t formatSet(char* out, size_t size, uint16_t count);
size_t formatCap(char* out, size_t size, uint16_t capacity);
size_t formatGet(char* out, size_t size);
// ROOM,<k>: the gate now counts room number k (1-based) of the ESP32's room list.
size_t formatRoom(char* out, size_t size, size_t k);

// "IN", "OUT", ... as written to Firebase `lastEvent`.
const char* reasonName(Reason r);
const char* errName(ErrCode e);

// A whole number 0..kValueMax as Firebase returns it ("12", maybe with surrounding spaces or
// quotes). False for null, negatives, fractions, text or out-of-range values.
bool parseNumber(const char* text, uint16_t* value);

// The reply to reading /rooms/<id>/count when the STM32 asks for a restore.
enum class RestoreValue : uint8_t {
  Count,    // a valid count: restore it
  Missing,  // "null": the room has no count yet, start at 0
  Invalid   // anything else (empty, garbage, out of range): treat as a failed read and retry
};
RestoreValue parseRestoreValue(const char* payload, uint16_t* count);

// Reads the `value` of a `command` node JSON like {"type":"setCount","value":4}.
// False if the JSON is null/empty, the type isn't setCount, or the value is invalid.
bool parseCommandJson(const char* json, uint16_t* value);

}  // namespace protocol
