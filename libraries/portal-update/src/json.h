// SPDX-License-Identifier: GPL-3.0-only
// A small, strict JSON reader and writer: what the release list, the manifests and the engine's own state files
// need, and nothing else. It reads untrusted data, so it bounds depth and keeps integers exact.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace portal::update::json {

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    bool integral = false;  ///< written without a fraction or exponent, and fits in int64
    int64_t integer = 0;
    std::string string;
    std::vector<Value> array;
    std::vector<std::pair<std::string, Value>> object;

    static Value of(bool b);
    static Value of(int64_t i);
    static Value of(uint64_t u);
    static Value of(int i) { return of(int64_t(i)); }
    static Value of(std::string s);
    static Value of(const char* s) { return of(std::string(s)); }
    static Value newArray();
    static Value newObject();

    /// Adds a member to an object. Keys are not checked for repeats: the writer's own objects never repeat one.
    Value& set(std::string key, Value v);
    Value& push(Value v);

    const Value* find(std::string_view key) const noexcept;

    bool isObject() const noexcept { return type == Type::Object; }
    bool isArray() const noexcept { return type == Type::Array; }
    bool isString() const noexcept { return type == Type::String; }

    std::optional<std::string_view> str(std::string_view key) const noexcept;
    std::optional<uint64_t> u64(std::string_view key) const noexcept;
    std::optional<bool> flag(std::string_view key) const noexcept;
};

/// The most values a document may hold, so a list of a million empty arrays is refused, not given a gigabyte: what
/// comes from the network unsigned (the release list) ...
inline constexpr size_t kMaxValues = size_t(1) << 19;
/// ... and a signed manifest or one of the engine's own files (portal-install.json, stage.json, apply.json), which
/// hold up to 32 values for each of a manifest's 200,000 files (manifest.cpp's kMaxFiles checks it).
inline constexpr size_t kManifestValues = size_t(200000) * 32;

/// Parses a whole document. On failure, `why` says where.
std::optional<Value> parse(std::string_view text, std::string* why = nullptr, size_t maxValues = kMaxValues);

void write(std::string& out, const Value& value);
std::string write(const Value& value);

}  // namespace portal::update::json
