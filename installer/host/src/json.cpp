// SPDX-License-Identifier: GPL-3.0-only
#include "json.h"

#include <charconv>
#include <cmath>
#include <cstdio>

namespace installer::json {

namespace {

const Value kNull;
const Value::Array kNoItems;
const Value::Object kNoMembers;

class Parser {
   public:
    explicit Parser(std::string_view text) : m_s(text) {}

    std::optional<Value> document()
    {
        auto v = value(0);
        space();
        if (!v || m_i != m_s.size())
            return std::nullopt;
        return v;
    }

   private:
    void space()
    {
        while (m_i < m_s.size() && (m_s[m_i] == ' ' || m_s[m_i] == '\t' || m_s[m_i] == '\n' || m_s[m_i] == '\r'))
            ++m_i;
    }

    bool literal(std::string_view word)
    {
        if (m_s.substr(m_i, word.size()) != word)
            return false;
        m_i += word.size();
        return true;
    }

    static void utf8(std::string& out, uint32_t c)
    {
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }

    bool hex4(uint32_t& out)
    {
        if (m_i + 4 > m_s.size())
            return false;
        out = 0;
        for (int k = 0; k < 4; ++k) {
            char c = m_s[m_i++];
            out <<= 4;
            if (c >= '0' && c <= '9')
                out |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f')
                out |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                out |= static_cast<uint32_t>(c - 'A' + 10);
            else
                return false;
        }
        return true;
    }

    std::optional<std::string> string()
    {
        if (m_i >= m_s.size() || m_s[m_i] != '"')
            return std::nullopt;
        ++m_i;
        std::string out;
        while (m_i < m_s.size()) {
            char c = m_s[m_i++];
            if (c == '"')
                return out;
            if (static_cast<unsigned char>(c) < 0x20)
                return std::nullopt;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (m_i >= m_s.size())
                return std::nullopt;
            char e = m_s[m_i++];
            switch (e) {
                case '"':
                    out += '"';
                    break;
                case '\\':
                    out += '\\';
                    break;
                case '/':
                    out += '/';
                    break;
                case 'b':
                    out += '\b';
                    break;
                case 'f':
                    out += '\f';
                    break;
                case 'n':
                    out += '\n';
                    break;
                case 'r':
                    out += '\r';
                    break;
                case 't':
                    out += '\t';
                    break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!hex4(cp))
                        return std::nullopt;
                    if (cp >= 0xD800 && cp < 0xDC00) {
                        uint32_t lo = 0;
                        if (!literal("\\u") || !hex4(lo) || lo < 0xDC00 || lo > 0xDFFF)
                            return std::nullopt;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return std::nullopt;
                    }
                    utf8(out, cp);
                    break;
                }
                default:
                    return std::nullopt;
            }
        }
        return std::nullopt;
    }

    std::optional<Value> value(int depth)
    {
        if (depth > 64)
            return std::nullopt;
        space();
        if (m_i >= m_s.size())
            return std::nullopt;
        char c = m_s[m_i];
        if (c == '{') {
            ++m_i;
            Value::Object members;
            space();
            if (m_i < m_s.size() && m_s[m_i] == '}') {
                ++m_i;
                return Value(std::move(members));
            }
            for (;;) {
                space();
                auto key = string();
                space();
                if (!key || m_i >= m_s.size() || m_s[m_i] != ':')
                    return std::nullopt;
                ++m_i;
                auto v = value(depth + 1);
                if (!v)
                    return std::nullopt;
                members.emplace_back(std::move(*key), std::move(*v));
                space();
                if (m_i < m_s.size() && m_s[m_i] == ',') {
                    ++m_i;
                    continue;
                }
                if (m_i < m_s.size() && m_s[m_i] == '}') {
                    ++m_i;
                    return Value(std::move(members));
                }
                return std::nullopt;
            }
        }
        if (c == '[') {
            ++m_i;
            Value::Array items;
            space();
            if (m_i < m_s.size() && m_s[m_i] == ']') {
                ++m_i;
                return Value(std::move(items));
            }
            for (;;) {
                auto v = value(depth + 1);
                if (!v)
                    return std::nullopt;
                items.push_back(std::move(*v));
                space();
                if (m_i < m_s.size() && m_s[m_i] == ',') {
                    ++m_i;
                    continue;
                }
                if (m_i < m_s.size() && m_s[m_i] == ']') {
                    ++m_i;
                    return Value(std::move(items));
                }
                return std::nullopt;
            }
        }
        if (c == '"') {
            auto s = string();
            if (!s)
                return std::nullopt;
            return Value(std::move(*s));
        }
        if (literal("true"))
            return Value(true);
        if (literal("false"))
            return Value(false);
        if (literal("null"))
            return Value();
        size_t start = m_i;
        if (m_i < m_s.size() && m_s[m_i] == '-')
            ++m_i;
        while (m_i < m_s.size() && ((m_s[m_i] >= '0' && m_s[m_i] <= '9') || m_s[m_i] == '.' || m_s[m_i] == 'e' || m_s[m_i] == 'E' ||
                                    m_s[m_i] == '+' || m_s[m_i] == '-'))
            ++m_i;
        double d = 0;
        auto [end, ec] = std::from_chars(m_s.data() + start, m_s.data() + m_i, d);
        if (ec != std::errc() || end != m_s.data() + m_i || start == m_i)
            return std::nullopt;
        return Value(d);
    }

    std::string_view m_s;
    size_t m_i = 0;
};

void escape(std::string& out, const std::string& s)
{
    out += '"';
    for (char ch : s) {
        auto c = static_cast<unsigned char>(ch);
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += ch;
                }
        }
    }
    out += '"';
}

}  // namespace

const Value& Value::operator[](std::string_view key) const
{
    if (m_type != Type::Object)
        return kNull;
    for (const auto& [k, v] : *m_object)
        if (k == key)
            return v;
    return kNull;
}

Value& Value::set(std::string key, Value v)
{
    if (m_type != Type::Object) {
        m_type = Type::Object;
        m_object = std::make_shared<Object>();
    } else if (m_object.use_count() > 1) {
        m_object = std::make_shared<Object>(*m_object);
    }
    for (auto& [k, existing] : *m_object)
        if (k == key) {
            existing = std::move(v);
            return *this;
        }
    m_object->emplace_back(std::move(key), std::move(v));
    return *this;
}

Value& Value::push(Value v)
{
    if (m_type != Type::Array) {
        m_type = Type::Array;
        m_array = std::make_shared<Array>();
    } else if (m_array.use_count() > 1) {
        m_array = std::make_shared<Array>(*m_array);
    }
    m_array->push_back(std::move(v));
    return *this;
}

const Value::Array& Value::items() const
{
    return m_type == Type::Array ? *m_array : kNoItems;
}

const Value::Object& Value::members() const
{
    return m_type == Type::Object ? *m_object : kNoMembers;
}

void Value::dumpTo(std::string& out) const
{
    switch (m_type) {
        case Type::Null:
            out += "null";
            break;
        case Type::Bool:
            out += m_bool ? "true" : "false";
            break;
        case Type::Number: {
            if (!std::isfinite(m_number)) {
                out += "null";
                break;
            }
            char buf[32];
            double whole = 0;
            if (std::modf(m_number, &whole) == 0 && std::fabs(m_number) < 9.0e15) {
                out.append(buf, std::to_chars(buf, buf + sizeof(buf), static_cast<int64_t>(m_number)).ptr);
            } else {
                out.append(buf, std::to_chars(buf, buf + sizeof(buf), m_number).ptr);
            }
            break;
        }
        case Type::String:
            escape(out, m_string);
            break;
        case Type::Array: {
            out += '[';
            bool first = true;
            for (const Value& v : *m_array) {
                if (!first)
                    out += ',';
                first = false;
                v.dumpTo(out);
            }
            out += ']';
            break;
        }
        case Type::Object: {
            out += '{';
            bool first = true;
            for (const auto& [k, v] : *m_object) {
                if (!first)
                    out += ',';
                first = false;
                escape(out, k);
                out += ':';
                v.dumpTo(out);
            }
            out += '}';
            break;
        }
    }
}

std::string Value::dump() const
{
    std::string out;
    dumpTo(out);
    return out;
}

std::optional<Value> parse(std::string_view text)
{
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF)
        text.remove_prefix(3);
    return Parser(text).document();
}

}  // namespace installer::json
