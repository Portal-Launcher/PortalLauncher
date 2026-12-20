// SPDX-License-Identifier: GPL-3.0-only
#include "json.h"

#include <charconv>
#include <cstdio>
#include <cstring>

namespace portal::update::json {

Value Value::of(bool b)
{
    Value v;
    v.type = Type::Bool;
    v.boolean = b;
    return v;
}

Value Value::of(int64_t i)
{
    Value v;
    v.type = Type::Number;
    v.integral = true;
    v.integer = i;
    v.number = static_cast<double>(i);
    return v;
}

Value Value::of(uint64_t u)
{
    return of(static_cast<int64_t>(u));
}

Value Value::of(std::string s)
{
    Value v;
    v.type = Type::String;
    v.string = std::move(s);
    return v;
}

Value Value::newArray()
{
    Value v;
    v.type = Type::Array;
    return v;
}

Value Value::newObject()
{
    Value v;
    v.type = Type::Object;
    return v;
}

Value& Value::set(std::string key, Value v)
{
    object.emplace_back(std::move(key), std::move(v));
    return object.back().second;
}

Value& Value::push(Value v)
{
    array.push_back(std::move(v));
    return array.back();
}

const Value* Value::find(std::string_view key) const noexcept
{
    if (type != Type::Object)
        return nullptr;
    for (const auto& [k, v] : object) {
        if (k == key)
            return &v;
    }
    return nullptr;
}

std::optional<std::string_view> Value::str(std::string_view key) const noexcept
{
    const Value* v = find(key);
    if (!v || v->type != Type::String)
        return std::nullopt;
    return std::string_view(v->string);
}

std::optional<uint64_t> Value::u64(std::string_view key) const noexcept
{
    const Value* v = find(key);
    if (!v || v->type != Type::Number || !v->integral || v->integer < 0)
        return std::nullopt;
    return static_cast<uint64_t>(v->integer);
}

std::optional<bool> Value::flag(std::string_view key) const noexcept
{
    const Value* v = find(key);
    if (!v || v->type != Type::Bool)
        return std::nullopt;
    return v->boolean;
}

namespace {

constexpr int kMaxDepth = 64;
constexpr size_t kMaxValues = size_t(1) << 19;

struct Parser {
    std::string_view text;
    size_t at = 0;
    std::string why;
    size_t values = 0;  ///< so far: a list of a million empty arrays is refused, not given a gigabyte

    bool failAt(const char* what)
    {
        if (why.empty()) {
            char buffer[96];
            std::snprintf(buffer, sizeof buffer, "%s at byte %zu", what, at);
            why = buffer;
        }
        return false;
    }

    void space()
    {
        while (at < text.size() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\n' || text[at] == '\r'))
            ++at;
    }

    bool literal(std::string_view word)
    {
        if (text.substr(at, word.size()) != word)
            return failAt("unexpected word");
        at += word.size();
        return true;
    }

    static int hexDigit(char c)
    {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        return -1;
    }

    bool hex4(uint32_t& out)
    {
        if (at + 4 > text.size())
            return failAt("short \\u escape");
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const int d = hexDigit(text[at++]);
            if (d < 0)
                return failAt("bad \\u escape");
            out = out * 16 + static_cast<uint32_t>(d);
        }
        return true;
    }

    static void utf8(std::string& out, uint32_t cp)
    {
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

    bool string(std::string& out)
    {
        ++at;  // the opening quote
        for (;;) {
            // copy a run of plain characters at once
            const size_t start = at;
            while (at < text.size() && text[at] != '"' && text[at] != '\\' && static_cast<unsigned char>(text[at]) >= 0x20)
                ++at;
            out.append(text.substr(start, at - start));
            if (at >= text.size())
                return failAt("unterminated string");
            const char c = text[at];
            if (c == '"') {
                ++at;
                return true;
            }
            if (c != '\\')
                return failAt("control character in a string");
            if (++at >= text.size())
                return failAt("unterminated escape");
            const char e = text[at++];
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
                        return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        uint32_t low = 0;
                        if (text.substr(at, 2) != "\\u")
                            return failAt("lone surrogate");
                        at += 2;
                        if (!hex4(low))
                            return false;
                        if (low < 0xDC00 || low > 0xDFFF)
                            return failAt("bad surrogate pair");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return failAt("lone surrogate");
                    }
                    if (cp == 0)
                        cp = 0xFFFD;  // a NUL in a release body must not make the whole list unreadable
                    utf8(out, cp);
                    break;
                }
                default:
                    return failAt("bad escape");
            }
        }
    }

    bool number(Value& v)
    {
        const size_t start = at;
        if (at < text.size() && text[at] == '-')
            ++at;
        if (at >= text.size() || text[at] < '0' || text[at] > '9')
            return failAt("bad number");
        if (text[at] == '0')
            ++at;
        else
            while (at < text.size() && text[at] >= '0' && text[at] <= '9')
                ++at;
        bool fraction = false;
        if (at < text.size() && text[at] == '.') {
            fraction = true;
            ++at;
            if (at >= text.size() || text[at] < '0' || text[at] > '9')
                return failAt("bad fraction");
            while (at < text.size() && text[at] >= '0' && text[at] <= '9')
                ++at;
        }
        if (at < text.size() && (text[at] == 'e' || text[at] == 'E')) {
            fraction = true;
            ++at;
            if (at < text.size() && (text[at] == '+' || text[at] == '-'))
                ++at;
            if (at >= text.size() || text[at] < '0' || text[at] > '9')
                return failAt("bad exponent");
            while (at < text.size() && text[at] >= '0' && text[at] <= '9')
                ++at;
        }
        const char* first = text.data() + start;
        const char* last = text.data() + at;
        v.type = Value::Type::Number;
        if (!fraction) {
            int64_t i = 0;
            const auto [end, ec] = std::from_chars(first, last, i);
            if (ec == std::errc() && end == last) {
                v.integral = true;
                v.integer = i;
                v.number = static_cast<double>(i);
                return true;
            }
        }
        double d = 0;
        const auto [end, ec] = std::from_chars(first, last, d);
        if (ec != std::errc() || end != last)
            return failAt("number out of range");
        v.number = d;
        return true;
    }

    bool value(Value& v, int depth)
    {
        if (depth > kMaxDepth)
            return failAt("nested too deep");
        if (++values > kMaxValues)
            return failAt("too many values");
        space();
        if (at >= text.size())
            return failAt("unexpected end");
        const char c = text[at];
        switch (c) {
            case '{': {
                v.type = Value::Type::Object;
                ++at;
                space();
                if (at < text.size() && text[at] == '}') {
                    ++at;
                    return true;
                }
                for (;;) {
                    space();
                    if (at >= text.size() || text[at] != '"')
                        return failAt("expected a key");
                    std::string key;
                    if (!string(key))
                        return false;
                    space();
                    if (at >= text.size() || text[at] != ':')
                        return failAt("expected ':'");
                    ++at;
                    v.object.emplace_back(std::move(key), Value{});
                    if (!value(v.object.back().second, depth + 1))
                        return false;
                    space();
                    if (at < text.size() && text[at] == ',') {
                        ++at;
                        continue;
                    }
                    if (at < text.size() && text[at] == '}') {
                        ++at;
                        return true;
                    }
                    return failAt("expected ',' or '}'");
                }
            }
            case '[': {
                v.type = Value::Type::Array;
                ++at;
                space();
                if (at < text.size() && text[at] == ']') {
                    ++at;
                    return true;
                }
                for (;;) {
                    v.array.emplace_back();
                    if (!value(v.array.back(), depth + 1))
                        return false;
                    space();
                    if (at < text.size() && text[at] == ',') {
                        ++at;
                        continue;
                    }
                    if (at < text.size() && text[at] == ']') {
                        ++at;
                        return true;
                    }
                    return failAt("expected ',' or ']'");
                }
            }
            case '"':
                v.type = Value::Type::String;
                return string(v.string);
            case 't':
                v.type = Value::Type::Bool;
                v.boolean = true;
                return literal("true");
            case 'f':
                v.type = Value::Type::Bool;
                return literal("false");
            case 'n':
                return literal("null");
            default:
                return number(v);
        }
    }
};

void writeString(std::string& out, std::string_view s)
{
    out += '"';
    size_t start = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c >= 0x20 && c != '"' && c != '\\')
            continue;
        out.append(s.substr(start, i - start));
        start = i + 1;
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
            default: {
                char buffer[8];
                std::snprintf(buffer, sizeof buffer, "\\u%04x", static_cast<unsigned>(c));
                out += buffer;
            }
        }
    }
    out.append(s.substr(start));
    out += '"';
}

}  // namespace

std::optional<Value> parse(std::string_view text, std::string* why)
{
    // a byte order mark is not JSON, but a hand-edited file may carry one
    if (text.starts_with("\xEF\xBB\xBF"))
        text.remove_prefix(3);
    Parser p{ text };
    Value v;
    if (p.value(v, 0)) {
        p.space();
        if (p.at == text.size())
            return v;
        p.failAt("trailing characters");
    }
    if (why)
        *why = p.why;
    return std::nullopt;
}

void write(std::string& out, const Value& value)
{
    switch (value.type) {
        case Value::Type::Null:
            out += "null";
            break;
        case Value::Type::Bool:
            out += value.boolean ? "true" : "false";
            break;
        case Value::Type::Number: {
            char buffer[32];
            const auto [end, ec] = value.integral ? std::to_chars(buffer, buffer + sizeof buffer, value.integer)
                                                  : std::to_chars(buffer, buffer + sizeof buffer, value.number);
            out.append(buffer, ec == std::errc() ? end : buffer);
            break;
        }
        case Value::Type::String:
            writeString(out, value.string);
            break;
        case Value::Type::Array: {
            out += '[';
            bool first = true;
            for (const auto& item : value.array) {
                if (!first)
                    out += ',';
                first = false;
                write(out, item);
            }
            out += ']';
            break;
        }
        case Value::Type::Object: {
            out += '{';
            bool first = true;
            for (const auto& [key, item] : value.object) {
                if (!first)
                    out += ',';
                first = false;
                writeString(out, key);
                out += ':';
                write(out, item);
            }
            out += '}';
            break;
        }
    }
}

std::string write(const Value& value)
{
    std::string out;
    write(out, value);
    return out;
}

}  // namespace portal::update::json
