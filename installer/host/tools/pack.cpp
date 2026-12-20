// SPDX-License-Identifier: GPL-3.0-only
// Packs the installer's page into one blob that the program carries as a resource (src/pack.h reads it).
//
//   portal-pack <out> <folder>
//
// Every file under <folder> goes in, sorted, so the same page always makes the same bytes, except the
// stand-in host (dev/), dot files, node_modules and Markdown. The file data is compressed as one stream with
// Windows' own compressor (no library in the program to unpack it), LZMS when that is clearly smaller,
// else XPRESS with Huffman, which unpacks faster.
//
// Layout, little endian:
//   "PLPK" u32 version=1 u32 method u32 count u64 rawSize u64 packedSize
//   count x { u16 pathBytes, path (UTF-8, '/'), u32 offset, u32 size }
//   packedSize bytes of (compressed) file data

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <compressapi.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string utf8(const std::wstring& w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

bool skipped(const fs::path& rel)
{
    bool first = true;
    for (const fs::path& part : rel) {
        std::wstring p = part.native();
        if (p.empty())
            continue;
        if (p[0] == L'.' || p == L"node_modules" || (first && p == L"dev"))
            return true;
        first = false;
    }
    std::wstring ext = rel.extension().native();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    return ext == L".md";
}

std::vector<char> compress(DWORD algorithm, const std::vector<char>& raw)
{
    COMPRESSOR_HANDLE c = nullptr;
    if (!CreateCompressor(algorithm, nullptr, &c))
        return {};
    SIZE_T need = 0;
    Compress(c, raw.data(), raw.size(), nullptr, 0, &need);
    std::vector<char> out(need);
    SIZE_T got = 0;
    BOOL ok = Compress(c, raw.data(), raw.size(), out.data(), out.size(), &got);
    CloseCompressor(c);
    if (!ok)
        return {};
    out.resize(got);
    return out;
}

template <typename T>
void put(std::vector<char>& out, T v)
{
    const char* p = reinterpret_cast<const char*>(&v);
    out.insert(out.end(), p, p + sizeof(T));
}

}  // namespace

int wmain(int argc, wchar_t** argv)
{
    if (argc != 3) {
        fwprintf(stderr, L"usage: portal-pack <out> <folder>\n");
        return 2;
    }
    fs::path out = argv[1];
    fs::path root = fs::absolute(argv[2]);
    struct Item {
        std::string path;
        fs::path file;
    };
    std::vector<Item> items;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, ec), end; it != end; it.increment(ec)) {
        if (ec)
            break;
        fs::path rel = it->path().lexically_relative(root);
        if (it->is_directory(ec)) {
            if (skipped(rel))
                it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec) || skipped(rel))
            continue;
        items.push_back({ utf8(rel.generic_wstring()), it->path() });
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.path < b.path; });
    bool hasIndex = std::any_of(items.begin(), items.end(), [](const Item& i) { return i.path == "index.html"; });
    if (!hasIndex) {
        fwprintf(stderr, L"portal-pack: %ls has no index.html\n", root.c_str());
        return 1;
    }

    std::vector<char> raw, index;
    for (const Item& i : items) {
        std::ifstream in(i.file, std::ios::binary);
        std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        put<uint16_t>(index, static_cast<uint16_t>(i.path.size()));
        index.insert(index.end(), i.path.begin(), i.path.end());
        put<uint32_t>(index, static_cast<uint32_t>(raw.size()));
        put<uint32_t>(index, static_cast<uint32_t>(data.size()));
        raw.insert(raw.end(), data.begin(), data.end());
    }

    std::vector<char> lzms = compress(COMPRESS_ALGORITHM_LZMS, raw);
    std::vector<char> xpress = compress(COMPRESS_ALGORITHM_XPRESS_HUFF, raw);
    DWORD method = 0;
    const std::vector<char>* body = &raw;
    if (!xpress.empty() && xpress.size() < raw.size()) {
        method = COMPRESS_ALGORITHM_XPRESS_HUFF;
        body = &xpress;
    }
    if (!lzms.empty() && lzms.size() < body->size() * 95 / 100) {
        method = COMPRESS_ALGORITHM_LZMS;
        body = &lzms;
    }

    std::vector<char> blob = { 'P', 'L', 'P', 'K' };
    put<uint32_t>(blob, 1);
    put<uint32_t>(blob, method);
    put<uint32_t>(blob, static_cast<uint32_t>(items.size()));
    put<uint64_t>(blob, raw.size());
    put<uint64_t>(blob, body->size());
    blob.insert(blob.end(), index.begin(), index.end());
    blob.insert(blob.end(), body->begin(), body->end());

    fs::create_directories(out.parent_path(), ec);
    std::ofstream o(out, std::ios::binary | std::ios::trunc);
    o.write(blob.data(), static_cast<std::streamsize>(blob.size()));
    if (!o) {
        fwprintf(stderr, L"portal-pack: could not write %ls\n", out.c_str());
        return 1;
    }
    wprintf(L"portal-pack: %zu files, %zu bytes, %zu packed (%ls)\n", items.size(), raw.size(), blob.size(),
            method == COMPRESS_ALGORITHM_LZMS ? L"LZMS"
            : method                          ? L"XPRESS"
                                              : L"stored");
    return 0;
}
