#include "FlatJson.h"

#include <cstdio>

namespace latido {

void appendUtf8(std::string& out, uint32_t cp) {
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

void appendJsonEscaped(std::string& out, const std::string& s) {
  out.push_back('"');
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
    }
  }
  out.push_back('"');
}

bool FlatJson::fail(const char* msg) {
  err_ = msg;
  return false;
}

void FlatJson::skipWs() {
  const std::string& s = *in_;
  while (pos_ < s.size() &&
         (s[pos_] == ' ' || s[pos_] == '\n' || s[pos_] == '\r' || s[pos_] == '\t')) {
    ++pos_;
  }
}

bool FlatJson::parseHex4(uint32_t& out) {
  const std::string& s = *in_;
  if (pos_ + 4 > s.size()) return fail("short \\u escape");
  out = 0;
  for (int i = 0; i < 4; ++i) {
    char c = s[pos_++];
    out <<= 4;
    if (c >= '0' && c <= '9') out |= static_cast<uint32_t>(c - '0');
    else if (c >= 'a' && c <= 'f') out |= static_cast<uint32_t>(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') out |= static_cast<uint32_t>(c - 'A' + 10);
    else return fail("bad hex in \\u escape");
  }
  return true;
}

bool FlatJson::parseString(std::string& out) {
  const std::string& s = *in_;
  if (pos_ >= s.size() || s[pos_] != '"') return fail("expected string");
  ++pos_;
  out.clear();
  while (pos_ < s.size()) {
    unsigned char c = static_cast<unsigned char>(s[pos_++]);
    if (c == '"') return true;
    if (c < 0x20) return fail("control char in string");
    if (c != '\\') {
      out.push_back(static_cast<char>(c));
      continue;
    }
    if (pos_ >= s.size()) return fail("unterminated escape");
    char e = s[pos_++];
    switch (e) {
      case '"': out.push_back('"'); break;
      case '\\': out.push_back('\\'); break;
      case '/': out.push_back('/'); break;
      case 'b': out.push_back('\b'); break;
      case 'f': out.push_back('\f'); break;
      case 'n': out.push_back('\n'); break;
      case 'r': out.push_back('\r'); break;
      case 't': out.push_back('\t'); break;
      case 'u': {
        uint32_t cp;
        if (!parseHex4(cp)) return false;
        if (cp >= 0xD800 && cp <= 0xDBFF) {
          if (pos_ + 2 > s.size() || s[pos_] != '\\' || s[pos_ + 1] != 'u') {
            return fail("lone high surrogate");
          }
          pos_ += 2;
          uint32_t lo;
          if (!parseHex4(lo)) return false;
          if (lo < 0xDC00 || lo > 0xDFFF) return fail("bad low surrogate");
          cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
          return fail("lone low surrogate");
        }
        appendUtf8(out, cp);
        break;
      }
      default:
        return fail("unknown escape");
    }
  }
  return fail("unterminated string");
}

bool FlatJson::parseNumber(int64_t& out) {
  const std::string& s = *in_;
  bool neg = false;
  if (pos_ < s.size() && s[pos_] == '-') {
    neg = true;
    ++pos_;
  }
  size_t start = pos_;
  int64_t v = 0;
  while (pos_ < s.size() && s[pos_] >= '0' && s[pos_] <= '9') {
    if (pos_ - start >= 18) return fail("number too long");
    v = v * 10 + (s[pos_] - '0');
    ++pos_;
  }
  if (pos_ == start) return fail("expected digits");
  if (pos_ < s.size() && (s[pos_] == '.' || s[pos_] == 'e' || s[pos_] == 'E')) {
    return fail("only integers allowed");
  }
  out = neg ? -v : v;
  return true;
}

bool FlatJson::parseValue(JsonValue& out) {
  const std::string& s = *in_;
  if (pos_ >= s.size()) return fail("expected value");
  char c = s[pos_];
  if (c == '"') {
    out.type = JsonValue::Type::String;
    return parseString(out.str);
  }
  if (c == '{' || c == '[') return fail("nested values not allowed");
  if (c == '-' || (c >= '0' && c <= '9')) {
    out.type = JsonValue::Type::Int;
    return parseNumber(out.num);
  }
  if (s.compare(pos_, 4, "true") == 0) {
    pos_ += 4;
    out.type = JsonValue::Type::Bool;
    out.b = true;
    return true;
  }
  if (s.compare(pos_, 5, "false") == 0) {
    pos_ += 5;
    out.type = JsonValue::Type::Bool;
    out.b = false;
    return true;
  }
  if (s.compare(pos_, 4, "null") == 0) {
    pos_ += 4;
    out.type = JsonValue::Type::Null;
    return true;
  }
  return fail("unexpected token");
}

bool FlatJson::parse(const std::string& in) {
  in_ = &in;
  pos_ = 0;
  err_.clear();
  fields_.clear();
  if (in.size() > kMaxInput) return fail("input too large");
  skipWs();
  if (pos_ >= in.size() || in[pos_] != '{') return fail("expected object");
  ++pos_;
  skipWs();
  if (pos_ < in.size() && in[pos_] == '}') {
    ++pos_;
  } else {
    while (true) {
      skipWs();
      JsonField f;
      if (!parseString(f.key)) return false;
      if (get(f.key)) return fail("duplicate key");
      skipWs();
      if (pos_ >= in.size() || in[pos_] != ':') return fail("expected ':'");
      ++pos_;
      skipWs();
      if (!parseValue(f.val)) return false;
      if (fields_.size() >= kMaxFields) return fail("too many fields");
      fields_.push_back(f);
      skipWs();
      if (pos_ < in.size() && in[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (pos_ < in.size() && in[pos_] == '}') {
        ++pos_;
        break;
      }
      return fail("expected ',' or '}'");
    }
  }
  skipWs();
  if (pos_ != in.size()) return fail("trailing characters");
  return true;
}

const JsonValue* FlatJson::get(const std::string& key) const {
  for (const auto& f : fields_) {
    if (f.key == key) return &f.val;
  }
  return nullptr;
}

bool FlatJson::getString(const std::string& key, std::string& out) const {
  const JsonValue* v = get(key);
  if (!v || v->type != JsonValue::Type::String) return false;
  out = v->str;
  return true;
}

bool FlatJson::getInt(const std::string& key, int64_t& out) const {
  const JsonValue* v = get(key);
  if (!v || v->type != JsonValue::Type::Int) return false;
  out = v->num;
  return true;
}

bool FlatJson::getBool(const std::string& key, bool& out) const {
  const JsonValue* v = get(key);
  if (!v || v->type != JsonValue::Type::Bool) return false;
  out = v->b;
  return true;
}

void JsonWriter::key(const char* k) {
  if (!first_) out_.push_back(',');
  first_ = false;
  appendJsonEscaped(out_, k);
  out_.push_back(':');
}

JsonWriter& JsonWriter::str(const char* k, const std::string& v) {
  key(k);
  appendJsonEscaped(out_, v);
  return *this;
}

JsonWriter& JsonWriter::num(const char* k, int64_t v) {
  key(k);
  char buf[24];
  snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(v));
  out_ += buf;
  return *this;
}

JsonWriter& JsonWriter::boolean(const char* k, bool v) {
  key(k);
  out_ += v ? "true" : "false";
  return *this;
}

std::string JsonWriter::done() {
  out_.push_back('}');
  std::string r = out_;
  out_ = "{";
  first_ = true;
  return r;
}

}  // namespace latido
