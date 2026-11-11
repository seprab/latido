// FlatJson: a tiny, allocation-light JSON reader/writer for flat objects.
// The Latido protocol only uses flat objects with string/int/bool/null values,
// so this avoids pulling a full JSON library into the core (and keeps the core
// testable on a desktop with plain g++).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace latido {

struct JsonValue {
  enum class Type : uint8_t { String, Int, Bool, Null };
  Type type = Type::Null;
  std::string str;
  int64_t num = 0;
  bool b = false;
};

struct JsonField {
  std::string key;
  JsonValue val;
};

class FlatJson {
 public:
  static const size_t kMaxFields = 16;
  static const size_t kMaxInput = 1024;

  // Parses `in`. Returns false (and sets error()) on any malformed input,
  // nested values, non-integer numbers or duplicate keys.
  bool parse(const std::string& in);

  const std::string& error() const { return err_; }
  const std::vector<JsonField>& fields() const { return fields_; }

  const JsonValue* get(const std::string& key) const;
  bool has(const std::string& key) const { return get(key) != nullptr; }
  bool getString(const std::string& key, std::string& out) const;
  bool getInt(const std::string& key, int64_t& out) const;
  bool getBool(const std::string& key, bool& out) const;

 private:
  bool fail(const char* msg);
  void skipWs();
  bool parseString(std::string& out);
  bool parseValue(JsonValue& out);
  bool parseNumber(int64_t& out);
  bool parseHex4(uint32_t& out);

  const std::string* in_ = nullptr;
  size_t pos_ = 0;
  std::string err_;
  std::vector<JsonField> fields_;
};

// Builds a flat JSON object. Strings are escaped; UTF-8 bytes pass through.
class JsonWriter {
 public:
  JsonWriter& str(const char* key, const std::string& value);
  JsonWriter& num(const char* key, int64_t value);
  JsonWriter& boolean(const char* key, bool value);
  std::string done();

 private:
  void key(const char* k);
  std::string out_ = "{";
  bool first_ = true;
};

void appendUtf8(std::string& out, uint32_t codepoint);
void appendJsonEscaped(std::string& out, const std::string& s);

}  // namespace latido
