#include "core/json.h"

#include "core/text.h"

#include <cmath>
#include <cstdlib>
#include <format>

std::string JsonQuote(std::string_view text) {
    std::string out = "\"";
    for (unsigned char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) out += std::format("\\u{:04x}", (unsigned)c);
            else out += (char)c;
        }
    }
    return out + "\"";
}
std::string JsonQuote(const std::wstring& text) { return JsonQuote(std::string_view(Utf8(text))); }

JsonObject& JsonObject::Raw(std::string_view key, std::string_view json) {
    if (!fields_.empty()) fields_ += ",";
    fields_ += JsonQuote(key);
    fields_ += ":";
    fields_ += json;
    return *this;
}

JsonObject& JsonObject::Real(std::string_view key, double value, int decimals) {
    return Raw(key, std::format("{:.{}f}", std::isfinite(value) ? value : 0.0, decimals));
}

JsonObject& JsonObject::Merge(const JsonObject& other) {
    if (other.fields_.empty()) return *this;
    if (!fields_.empty()) fields_ += ",";
    fields_ += other.fields_;
    return *this;
}

JsonArray& JsonArray::Raw(std::string_view json) {
    if (!items_.empty()) items_ += ",";
    items_ += json;
    return *this;
}

const JsonValue* JsonValue::Find(std::string_view key) const {
    for (auto& [name, value] : members)
        if (name == key) return &value;
    return nullptr;
}

std::string JsonValue::Text(std::string_view key) const {
    const JsonValue* value = Find(key);
    return value ? value->text : std::string();
}

double JsonValue::Number(std::string_view key) const {
    const JsonValue* value = Find(key);
    return value ? std::atof(value->text.c_str()) : 0.0;
}

void JsonValue::Set(std::string_view key, std::string_view value) {
    JsonValue changed;
    changed.type = Type::String;
    changed.text = value;
    for (auto& [name, old] : members)
        if (name == key) { old = std::move(changed); return; }
    members.emplace_back(std::string(key), std::move(changed));
}

std::string JsonValue::Dump() const {
    switch (type) {
    case Type::Null: return "null";
    case Type::String: return JsonQuote(std::string_view(text));
    case Type::Array: {
        JsonArray array;
        for (auto& item : items) array.Raw(item.Dump());
        return array.Str();
    }
    case Type::Object: {
        JsonObject object;
        for (auto& [key, value] : members) object.Raw(key, value.Dump());
        return object.Str();
    }
    default: return text;
    }
}

namespace {
class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {
        if (text_.starts_with("\xEF\xBB\xBF")) at_ = 3;  // editors may save the file with a BOM
    }

    bool Document(JsonValue& out) {
        if (!Value(out, 0)) return false;
        Skip();
        return at_ == text_.size();
    }

private:
    static constexpr int kMaxDepth = 64;

    void Skip() {
        while (at_ < text_.size() && std::string_view(" \t\r\n").find(text_[at_]) != std::string_view::npos) ++at_;
    }
    bool Take(char c) {
        Skip();
        if (at_ >= text_.size() || text_[at_] != c) return false;
        ++at_;
        return true;
    }

    bool Value(JsonValue& out, int depth) {
        Skip();
        if (at_ >= text_.size() || depth > kMaxDepth) return false;
        switch (text_[at_]) {
        case '{': return Object(out, depth);
        case '[': return Array(out, depth);
        case '"': out.type = JsonValue::Type::String; return String(out.text);
        default: return Bare(out);
        }
    }

    bool Object(JsonValue& out, int depth) {
        out.type = JsonValue::Type::Object;
        ++at_;
        if (Take('}')) return true;
        do {
            std::string key;
            JsonValue value;
            Skip();
            if (at_ >= text_.size() || text_[at_] != '"' || !String(key) || !Take(':') || !Value(value, depth + 1)) return false;
            out.members.emplace_back(std::move(key), std::move(value));
        } while (Take(','));
        return Take('}');
    }

    bool Array(JsonValue& out, int depth) {
        out.type = JsonValue::Type::Array;
        ++at_;
        if (Take(']')) return true;
        do {
            JsonValue value;
            if (!Value(value, depth + 1)) return false;
            out.items.push_back(std::move(value));
        } while (Take(','));
        return Take(']');
    }

    bool Bare(JsonValue& out) {
        size_t end = text_.find_first_of(",}] \t\r\n", at_);
        out.text = text_.substr(at_, end == std::string_view::npos ? end : end - at_);
        at_ += out.text.size();
        if (out.text == "null") { out.text.clear(); return true; }
        if (out.text == "true" || out.text == "false") { out.type = JsonValue::Type::Bool; return true; }
        out.type = JsonValue::Type::Number;
        char* stop = nullptr;
        std::strtod(out.text.c_str(), &stop);
        return !out.text.empty() && *stop == '\0';
    }

    bool Hex4(wchar_t& out) {
        if (at_ + 4 > text_.size()) return false;
        std::string digits(text_.substr(at_, 4));
        char* stop = nullptr;
        out = (wchar_t)std::strtoul(digits.c_str(), &stop, 16);
        at_ += 4;
        return *stop == '\0';
    }

    bool String(std::string& out) {
        out.clear();
        ++at_;
        while (at_ < text_.size()) {
            char c = text_[at_++];
            if (c == '"') return true;
            if (c != '\\') { out += c; continue; }
            if (at_ >= text_.size()) return false;
            switch (char escape = text_[at_++]) {
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                std::wstring unit(1, L'\0');
                if (!Hex4(unit[0])) return false;
                if (IS_HIGH_SURROGATE(unit[0]) && text_.substr(at_, 2) == "\\u") {
                    at_ += 2;
                    wchar_t low = 0;
                    if (!Hex4(low)) return false;
                    unit += low;
                }
                out += Utf8(unit);
                break;
            }
            default: out += escape;
            }
        }
        return false;
    }

    std::string_view text_;
    size_t at_ = 0;
};
}  // namespace

bool ParseJson(std::string_view text, JsonValue& out) {
    out = {};
    return Parser(text).Document(out);
}
