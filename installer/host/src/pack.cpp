// SPDX-License-Identifier: GPL-3.0-only
#include "pack.h"

#include "resource.h"

#include <compressapi.h>

#include <cstring>

namespace installer {

namespace {

template <typename T>
bool take(const char*& p, const char* end, T& out)
{
    if (static_cast<size_t>(end - p) < sizeof(T))
        return false;
    std::memcpy(&out, p, sizeof(T));
    p += sizeof(T);
    return true;
}

const wchar_t* mimeFor(std::string_view path)
{
    size_t dot = path.rfind('.');
    std::string ext = dot == std::string_view::npos ? std::string() : std::string(path.substr(dot + 1));
    for (char& c : ext)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    struct Type {
        const char* ext;
        const wchar_t* mime;
    };
    static const Type types[] = {
        { "html", L"text/html; charset=utf-8" },
        { "htm", L"text/html; charset=utf-8" },
        { "js", L"text/javascript; charset=utf-8" },
        { "mjs", L"text/javascript; charset=utf-8" },
        { "css", L"text/css; charset=utf-8" },
        { "json", L"application/json; charset=utf-8" },
        { "svg", L"image/svg+xml" },
        { "png", L"image/png" },
        { "jpg", L"image/jpeg" },
        { "jpeg", L"image/jpeg" },
        { "webp", L"image/webp" },
        { "avif", L"image/avif" },
        { "gif", L"image/gif" },
        { "ico", L"image/x-icon" },
        { "woff2", L"font/woff2" },
        { "woff", L"font/woff" },
        { "ttf", L"font/ttf" },
        { "otf", L"font/otf" },
        { "mp3", L"audio/mpeg" },
        { "ogg", L"audio/ogg" },
        { "opus", L"audio/ogg" },
        { "wav", L"audio/wav" },
        { "m4a", L"audio/mp4" },
        { "mp4", L"video/mp4" },
        { "webm", L"video/webm" },
        { "wasm", L"application/wasm" },
        { "txt", L"text/plain; charset=utf-8" },
        { "glsl", L"text/plain; charset=utf-8" },
    };
    for (const Type& t : types)
        if (ext == t.ext)
            return t.mime;
    return L"application/octet-stream";
}

}  // namespace

bool UiPack::load()
{
    HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_UI_PACK), RT_RCDATA);
    HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
    const char* p = mem ? static_cast<const char*>(LockResource(mem)) : nullptr;
    if (!p)
        return false;
    const char* end = p + SizeofResource(nullptr, res);
    char magic[4];
    uint32_t version = 0, method = 0, count = 0;
    uint64_t rawSize = 0, packedSize = 0;
    if (!take(p, end, magic) || std::memcmp(magic, "PLPK", 4) != 0 || !take(p, end, version) || version != 1 || !take(p, end, method) ||
        !take(p, end, count) || !take(p, end, rawSize) || !take(p, end, packedSize))
        return false;
    struct Index {
        std::string path;
        uint32_t offset, size;
    };
    std::vector<Index> index;
    index.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        uint16_t len = 0;
        Index e{};
        if (!take(p, end, len) || static_cast<size_t>(end - p) < len)
            return false;
        e.path.assign(p, len);
        p += len;
        if (!take(p, end, e.offset) || !take(p, end, e.size))
            return false;
        index.push_back(std::move(e));
    }
    if (static_cast<uint64_t>(end - p) < packedSize)
        return false;

    m_data.resize(static_cast<size_t>(rawSize));
    if (method == 0) {
        if (packedSize != rawSize)
            return false;
        std::memcpy(m_data.data(), p, m_data.size());
    } else {
        DECOMPRESSOR_HANDLE d = nullptr;
        if (!CreateDecompressor(method, nullptr, &d))
            return false;
        SIZE_T got = 0;
        BOOL ok = Decompress(d, p, static_cast<SIZE_T>(packedSize), m_data.data(), m_data.size(), &got);
        CloseDecompressor(d);
        if (!ok || got != rawSize)
            return false;
    }
    for (const Index& e : index) {
        if (static_cast<uint64_t>(e.offset) + e.size > rawSize)
            return false;
        m_files[e.path] = File{ std::string_view(m_data.data() + e.offset, e.size), mimeFor(e.path) };
    }
    return true;
}

const UiPack::File* UiPack::find(std::string_view path) const
{
    auto it = m_files.find(std::string(path));
    return it == m_files.end() ? nullptr : &it->second;
}

}  // namespace installer
