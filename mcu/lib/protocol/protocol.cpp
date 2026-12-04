#include "protocol.h"

#include <cstdio>
#include <cstring>

namespace protocol {

bool LineAssembler::push(char ch, char line[kMaxLine + 1]) {
  if (ch == '\r') return false;
  if (ch == '\n') {
    bool ok = !overflow_ && len_ > 0;
    if (ok) {
      memcpy(line, buf_, len_);
      line[len_] = '\0';
    }
    len_ = 0;
    overflow_ = false;
    return ok;
  }
  if (len_ >= kMaxLine) {
    overflow_ = true;
    return false;
  }
  buf_[len_++] = ch;
  return false;
}

// Strict unsigned decimal, 1-5 digits, <= kValueMax. `end` is where the number must stop.
static bool parseValue(const char* s, size_t n, uint16_t* value) {
  if (n == 0 || n > 5) return false;
  uint32_t v = 0;
  for (size_t i = 0; i < n; i++) {
    if (s[i] < '0' || s[i] > '9') return false;
    v = v * 10 + static_cast<uint32_t>(s[i] - '0');
  }
  if (v > kValueMax) return false;
  *value = static_cast<uint16_t>(v);
  return true;
}

static bool parseReason(const char* s, Reason* r) {
  static const struct { const char* name; Reason r; } kReasons[] = {
      {"IN", Reason::In}, {"OUT", Reason::Out}, {"SET", Reason::Set},
      {"BTN", Reason::Btn}, {"SYNC", Reason::Sync}};
  for (const auto& k : kReasons) {
    if (strcmp(s, k.name) == 0) {
      *r = k.r;
      return true;
    }
  }
  return false;
}

bool parseStm(const char* line, StmMessage* msg) {
  if (strcmp(line, "HELLO") == 0) {
    msg->type = StmMessage::Type::Hello;
    return true;
  }
  if (strncmp(line, "CNT,", 4) == 0) {
    const char* num = line + 4;
    const char* comma = strchr(num, ',');
    if (!comma) return false;
    uint16_t n;
    Reason r;
    if (!parseValue(num, static_cast<size_t>(comma - num), &n) || !parseReason(comma + 1, &r)) {
      return false;
    }
    msg->type = StmMessage::Type::Cnt;
    msg->count = n;
    msg->reason = r;
    return true;
  }
  if (strcmp(line, "ERR,BEAM") == 0 || strcmp(line, "ERR,US") == 0) {
    msg->type = StmMessage::Type::Err;
    msg->err = line[4] == 'B' ? ErrCode::Beam : ErrCode::Us;
    return true;
  }
  return false;
}

static size_t finish(int n, size_t size) {
  return (n > 0 && static_cast<size_t>(n) < size) ? static_cast<size_t>(n) : 0;
}

size_t formatSet(char* out, size_t size, uint16_t count) {
  return finish(snprintf(out, size, "SET,%u\n", static_cast<unsigned>(count)), size);
}

size_t formatCap(char* out, size_t size, uint16_t capacity) {
  return finish(snprintf(out, size, "CAP,%u\n", static_cast<unsigned>(capacity)), size);
}

size_t formatGet(char* out, size_t size) {
  return finish(snprintf(out, size, "GET\n"), size);
}

const char* reasonName(Reason r) {
  switch (r) {
    case Reason::In: return "IN";
    case Reason::Out: return "OUT";
    case Reason::Set: return "SET";
    case Reason::Btn: return "BTN";
    case Reason::Sync: return "SYNC";
  }
  return "SYNC";
}

const char* errName(ErrCode e) {
  return e == ErrCode::Beam ? "BEAM" : "US";
}

// Finds `"key"` then skips whitespace and a colon; returns the start of the value or nullptr.
static const char* findValue(const char* json, const char* key) {
  char quoted[24];
  snprintf(quoted, sizeof quoted, "\"%s\"", key);
  const char* p = strstr(json, quoted);
  if (!p) return nullptr;
  p += strlen(quoted);
  while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
  if (*p != ':') return nullptr;
  p++;
  while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
  return p;
}

bool parseNumber(const char* text, uint16_t* value) {
  if (!text) return false;
  const char* p = text;
  while (*p == ' ' || *p == '"') p++;
  size_t n = 0;
  while (p[n] >= '0' && p[n] <= '9') n++;
  const char* rest = p + n;
  while (*rest == ' ' || *rest == '"' || *rest == '\r' || *rest == '\n') rest++;
  if (*rest != '\0') return false;
  return parseValue(p, n, value);
}

RestoreValue parseRestoreValue(const char* payload, uint16_t* count) {
  if (!payload) return RestoreValue::Invalid;
  const char* p = payload;
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
  if (strncmp(p, "null", 4) == 0) {
    const char* rest = p + 4;
    while (*rest == ' ' || *rest == '\t' || *rest == '\r' || *rest == '\n') rest++;
    if (*rest == '\0') return RestoreValue::Missing;
  }
  return parseNumber(payload, count) ? RestoreValue::Count : RestoreValue::Invalid;
}

bool parseCommandJson(const char* json, uint16_t* value) {
  if (!json) return false;
  const char* type = findValue(json, "type");
  if (!type || strncmp(type, "\"setCount\"", 10) != 0) return false;
  const char* v = findValue(json, "value");
  if (!v) return false;
  size_t n = 0;
  while (v[n] >= '0' && v[n] <= '9') n++;
  // The number must end there (no "4.5", no "-1"; "-" fails the digit loop with n == 0).
  if (v[n] != '\0' && v[n] != ',' && v[n] != '}' && v[n] != ' ' && v[n] != '\t' && v[n] != '\n' &&
      v[n] != '\r') {
    return false;
  }
  return parseValue(v, n, value);
}

}  // namespace protocol
