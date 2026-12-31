// Small JSON writer and reader: one-line results on stdout, session files and settings.json.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

std::string JsonQuote(std::string_view text);
std::string JsonQuote(const std::wstring& text);

class JsonObject {
public:
    JsonObject& Text(std::string_view key, std::string_view value) { return Raw(key, JsonQuote(value)); }
    JsonObject& Text(std::string_view key, const std::wstring& value) { return Raw(key, JsonQuote(value)); }
    JsonObject& Int(std::string_view key, int64_t value) { return Raw(key, std::to_string(value)); }
    JsonObject& Real(std::string_view key, double value, int decimals = 3);
    JsonObject& Bool(std::string_view key, bool value) { return Raw(key, value ? "true" : "false"); }
    JsonObject& Raw(std::string_view key, std::string_view json);
    JsonObject& Merge(const JsonObject& other);  // appends the other object's fields
    bool Empty() const { return fields_.empty(); }
    std::string Str() const { return "{" + fields_ + "}"; }

private:
    std::string fields_;
};

class JsonArray {
public:
    JsonArray& Raw(std::string_view json);
    std::string Str() const { return "[" + items_ + "]"; }

private:
    std::string items_;
};

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    std::string text;  // string contents, or a number / bool exactly as written
    std::vector<JsonValue> items;
    std::vector<std::pair<std::string, JsonValue>> members;

    const JsonValue* Find(std::string_view key) const;
    std::string Text(std::string_view key) const;    // empty when missing
    double Number(std::string_view key) const;       // 0 when missing
    void Set(std::string_view key, std::string_view value);
    std::string Dump() const;
};

// Returns false for text that is not complete JSON; out then holds everything that was readable before the damage.
bool ParseJson(std::string_view text, JsonValue& out);
