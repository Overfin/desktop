// A small JSON reader and writer: what the app keeps (its server list,
// its window) and what it says to the page are small, plain JSON.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace overfin::json {

class Value {
public:
    enum class Kind { Null, Bool, Number, String, Array, Object };

    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool b) : kind_(Kind::Bool), bool_(b) {}
    Value(int n) : kind_(Kind::Number), number_(n) {}
    Value(long n) : kind_(Kind::Number), number_(static_cast<double>(n)) {}
    Value(long long n) : kind_(Kind::Number), number_(static_cast<double>(n)) {}
    Value(double n) : kind_(Kind::Number), number_(n) {}
    Value(const char *s) : kind_(Kind::String), string_(s) {}
    Value(std::string s) : kind_(Kind::String), string_(std::move(s)) {}

    static Value array() { Value v; v.kind_ = Kind::Array; return v; }
    static Value object() { Value v; v.kind_ = Kind::Object; return v; }

    Kind kind() const { return kind_; }
    bool is_null() const { return kind_ == Kind::Null; }
    bool is_bool() const { return kind_ == Kind::Bool; }
    bool is_number() const { return kind_ == Kind::Number; }
    bool is_string() const { return kind_ == Kind::String; }
    bool is_array() const { return kind_ == Kind::Array; }
    bool is_object() const { return kind_ == Kind::Object; }

    bool as_bool(bool fallback = false) const { return is_bool() ? bool_ : fallback; }
    double as_number(double fallback = 0) const { return is_number() ? number_ : fallback; }
    const std::string &as_string() const;
    std::string string_or(const std::string &fallback) const { return is_string() ? string_ : fallback; }

    // Arrays.
    const std::vector<Value> &items() const;
    Value &push(Value v);
    size_t size() const;

    // Objects: get answers null for a missing key or on anything else.
    const Value &get(const std::string &key) const;
    Value &set(const std::string &key, Value v);
    bool has(const std::string &key) const;
    const std::vector<std::pair<std::string, Value>> &members() const;

    std::string dump() const;

private:
    Kind kind_ = Kind::Null;
    bool bool_ = false;
    double number_ = 0;
    std::string string_;
    std::vector<Value> items_;
    // In the order set, as written.
    std::vector<std::pair<std::string, Value>> members_;
};

// parse reads a JSON text; nothing when it isn't one.
std::optional<Value> parse(const std::string &text);

// quote is a string as a JSON (and JavaScript) string literal.
std::string quote(const std::string &s);

} // namespace overfin::json
