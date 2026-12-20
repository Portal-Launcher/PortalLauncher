// SPDX-License-Identifier: GPL-3.0-only
// Just enough JSON for the bridge and portal-install.json: parse, read and write.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace installer::json {

class Value {
   public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    using Array = std::vector<Value>;
    using Object = std::vector<std::pair<std::string, Value>>;

    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool b) : m_type(Type::Bool), m_bool(b) {}
    Value(int n) : m_type(Type::Number), m_number(n) {}
    Value(unsigned n) : m_type(Type::Number), m_number(n) {}
    Value(long n) : m_type(Type::Number), m_number(n) {}
    Value(unsigned long n) : m_type(Type::Number), m_number(n) {}
    Value(int64_t n) : m_type(Type::Number), m_number(static_cast<double>(n)) {}
    Value(uint64_t n) : m_type(Type::Number), m_number(static_cast<double>(n)) {}
    Value(double n) : m_type(Type::Number), m_number(n) {}
    Value(const char* s) : m_type(Type::String), m_string(s) {}
    Value(std::string s) : m_type(Type::String), m_string(std::move(s)) {}
    Value(std::string_view s) : m_type(Type::String), m_string(s) {}
    Value(Array a) : m_type(Type::Array), m_array(std::make_shared<Array>(std::move(a))) {}
    Value(Object o) : m_type(Type::Object), m_object(std::make_shared<Object>(std::move(o))) {}

    static Value object() { return Value(Object{}); }
    static Value array() { return Value(Array{}); }

    Type type() const { return m_type; }
    bool isNull() const { return m_type == Type::Null; }
    bool isString() const { return m_type == Type::String; }
    bool isObject() const { return m_type == Type::Object; }
    bool isArray() const { return m_type == Type::Array; }

    // Members of an object; a missing member reads as null.
    const Value& operator[](std::string_view key) const;
    Value& set(std::string key, Value v);
    Value& push(Value v);

    std::string str(std::string fallback = {}) const { return m_type == Type::String ? m_string : fallback; }
    bool boolean(bool fallback = false) const { return m_type == Type::Bool ? m_bool : fallback; }
    double number(double fallback = 0) const { return m_type == Type::Number ? m_number : fallback; }
    const Array& items() const;
    const Object& members() const;

    std::string dump() const;

   private:
    void dumpTo(std::string& out) const;

    Type m_type = Type::Null;
    bool m_bool = false;
    double m_number = 0;
    std::string m_string;
    std::shared_ptr<Array> m_array;
    std::shared_ptr<Object> m_object;
};

std::optional<Value> parse(std::string_view text);

}  // namespace installer::json
