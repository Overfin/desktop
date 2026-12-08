#include "json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace overfin::json {

namespace {
const Value kNull;
const std::string kEmpty;
const std::vector<Value> kNoItems;
const std::vector<std::pair<std::string, Value>> kNoMembers;

// Deep enough for what the app reads; deeper is no JSON of its.
constexpr int kMaxDepth = 64;

struct Parser {
    const std::string &s;
    size_t i = 0;

    void space() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
    }

    bool literal(const char *word) {
        size_t n = std::char_traits<char>::length(word);
        if (s.compare(i, n, word) != 0) return false;
        i += n;
        return true;
    }

    static void utf8(std::string &out, unsigned long cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool hex4(unsigned long &cp) {
        if (i + 4 > s.size()) return false;
        cp = 0;
        for (int k = 0; k < 4; k++) {
            char c = s[i++];
            cp <<= 4;
            if (c >= '0' && c <= '9') cp |= c - '0';
            else if (c >= 'a' && c <= 'f') cp |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') cp |= c - 'A' + 10;
            else return false;
        }
        return true;
    }

    bool string(std::string &out) {
        if (i >= s.size() || s[i] != '"') return false;
        i++;
        while (i < s.size()) {
            char c = s[i++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i >= s.size()) return false;
            char e = s[i++];
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                unsigned long cp;
                if (!hex4(cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    unsigned long low;
                    if (i + 1 < s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                        i += 2;
                        if (!hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    } else {
                        cp = 0xFFFD;
                    }
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    cp = 0xFFFD;
                }
                utf8(out, cp);
                break;
            }
            default: return false;
            }
        }
        return false;
    }

    bool number(Value &out) {
        size_t start = i;
        if (i < s.size() && s[i] == '-') i++;
        if (i >= s.size() || !(s[i] >= '0' && s[i] <= '9')) return false;
        while (i < s.size() && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-')) i++;
        std::string text = s.substr(start, i - start);
        char *end = nullptr;
        double d = std::strtod(text.c_str(), &end);
        if (end == nullptr || *end != '\0' || !std::isfinite(d)) return false;
        out = Value(d);
        return true;
    }

    bool value(Value &out, int depth) {
        if (depth > kMaxDepth) return false;
        space();
        if (i >= s.size()) return false;
        char c = s[i];
        if (c == '{') {
            i++;
            out = Value::object();
            space();
            if (i < s.size() && s[i] == '}') { i++; return true; }
            while (true) {
                space();
                std::string key;
                if (!string(key)) return false;
                space();
                if (i >= s.size() || s[i] != ':') return false;
                i++;
                Value v;
                if (!value(v, depth + 1)) return false;
                out.set(key, std::move(v));
                space();
                if (i < s.size() && s[i] == ',') { i++; continue; }
                if (i < s.size() && s[i] == '}') { i++; return true; }
                return false;
            }
        }
        if (c == '[') {
            i++;
            out = Value::array();
            space();
            if (i < s.size() && s[i] == ']') { i++; return true; }
            while (true) {
                Value v;
                if (!value(v, depth + 1)) return false;
                out.push(std::move(v));
                space();
                if (i < s.size() && s[i] == ',') { i++; continue; }
                if (i < s.size() && s[i] == ']') { i++; return true; }
                return false;
            }
        }
        if (c == '"') {
            std::string str;
            if (!string(str)) return false;
            out = Value(std::move(str));
            return true;
        }
        if (literal("true")) { out = Value(true); return true; }
        if (literal("false")) { out = Value(false); return true; }
        if (literal("null")) { out = Value(); return true; }
        return number(out);
    }
};

void dump_to(const Value &v, std::string &out) {
    switch (v.kind()) {
    case Value::Kind::Null: out += "null"; break;
    case Value::Kind::Bool: out += v.as_bool() ? "true" : "false"; break;
    case Value::Kind::Number: {
        double d = v.as_number();
        if (!std::isfinite(d)) { out += "0"; break; }
        char buf[32];
        if (d == std::floor(d) && std::fabs(d) < 9.0e15) std::snprintf(buf, sizeof buf, "%.0f", d);
        else std::snprintf(buf, sizeof buf, "%.17g", d);
        out += buf;
        break;
    }
    case Value::Kind::String: out += quote(v.as_string()); break;
    case Value::Kind::Array: {
        out += '[';
        bool first = true;
        for (const auto &item : v.items()) {
            if (!first) out += ',';
            first = false;
            dump_to(item, out);
        }
        out += ']';
        break;
    }
    case Value::Kind::Object: {
        out += '{';
        bool first = true;
        for (const auto &[key, item] : v.members()) {
            if (!first) out += ',';
            first = false;
            out += quote(key);
            out += ':';
            dump_to(item, out);
        }
        out += '}';
        break;
    }
    }
}
} // namespace

const std::string &Value::as_string() const { return is_string() ? string_ : kEmpty; }

const std::vector<Value> &Value::items() const { return is_array() ? items_ : kNoItems; }

Value &Value::push(Value v) {
    if (!is_array()) *this = array();
    items_.push_back(std::move(v));
    return items_.back();
}

size_t Value::size() const {
    if (is_array()) return items_.size();
    if (is_object()) return members_.size();
    return 0;
}

const Value &Value::get(const std::string &key) const {
    if (!is_object()) return kNull;
    for (const auto &[k, v] : members_) if (k == key) return v;
    return kNull;
}

Value &Value::set(const std::string &key, Value v) {
    if (!is_object()) *this = object();
    for (auto &[k, existing] : members_) {
        if (k == key) {
            existing = std::move(v);
            return existing;
        }
    }
    members_.emplace_back(key, std::move(v));
    return members_.back().second;
}

bool Value::has(const std::string &key) const {
    if (!is_object()) return false;
    for (const auto &[k, v] : members_) if (k == key) return true;
    return false;
}

const std::vector<std::pair<std::string, Value>> &Value::members() const { return is_object() ? members_ : kNoMembers; }

std::string Value::dump() const {
    std::string out;
    dump_to(*this, out);
    return out;
}

std::optional<Value> parse(const std::string &text) {
    Parser p{text};
    Value v;
    if (!p.value(v, 0)) return std::nullopt;
    p.space();
    if (p.i != text.size()) return std::nullopt;
    return v;
}

std::string quote(const std::string &s) {
    std::string out = "\"";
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
                std::snprintf(buf, sizeof buf, "\\u%04x", c);
                out += buf;
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    // Line and paragraph separators end a line in older JavaScript.
    std::string safe;
    safe.reserve(out.size());
    for (size_t i = 0; i < out.size(); i++) {
        if (i + 2 < out.size() && static_cast<unsigned char>(out[i]) == 0xE2 && static_cast<unsigned char>(out[i + 1]) == 0x80 &&
            (static_cast<unsigned char>(out[i + 2]) == 0xA8 || static_cast<unsigned char>(out[i + 2]) == 0xA9)) {
            safe += static_cast<unsigned char>(out[i + 2]) == 0xA8 ? "\\u2028" : "\\u2029";
            i += 2;
        } else {
            safe += out[i];
        }
    }
    safe += '"';
    return safe;
}

} // namespace overfin::json
