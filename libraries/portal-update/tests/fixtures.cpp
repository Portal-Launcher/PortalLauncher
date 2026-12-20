// SPDX-License-Identifier: GPL-3.0-only
#include "fixtures.h"

#include <windows.h>

#include <bcrypt.h>
#include <zlib.h>

#include <algorithm>
#include <stdexcept>

namespace portal::update::testing {

namespace {

void le16(std::string& out, uint32_t v)
{
    out += static_cast<char>(v & 0xFF);
    out += static_cast<char>((v >> 8) & 0xFF);
}

void le32(std::string& out, uint32_t v)
{
    le16(out, v & 0xFFFF);
    le16(out, v >> 16);
}

void le64(std::string& out, uint64_t v)
{
    le32(out, static_cast<uint32_t>(v & 0xFFFFFFFFu));
    le32(out, static_cast<uint32_t>(v >> 32));
}

std::string deflateRaw(const std::string& data, int level)
{
    z_stream z{};
    if (deflateInit2(&z, level, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        throw std::runtime_error("deflateInit2");
    std::string out(deflateBound(&z, static_cast<uLong>(data.size())) + 16, '\0');
    z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    z.avail_in = static_cast<uInt>(data.size());
    z.next_out = reinterpret_cast<Bytef*>(out.data());
    z.avail_out = static_cast<uInt>(out.size());
    if (deflate(&z, Z_FINISH) != Z_STREAM_END)
        throw std::runtime_error("deflate");
    out.resize(z.total_out);
    deflateEnd(&z);
    return out;
}

std::string escape(const std::string& s)
{
    std::string out;
    for (const char c : s) {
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
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    static constexpr char kDigits[] = "0123456789abcdef";
                    out += "\\u00";
                    out += kDigits[(c >> 4) & 15];
                    out += kDigits[c & 15];
                } else {
                    out += c;
                }
        }
    }
    return out;
}

}  // namespace

std::string sha256Hex(const std::string& bytes)
{
    uint8_t digest[32];
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),
               static_cast<ULONG>(bytes.size()), digest, sizeof digest);
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string hex;
    for (const uint8_t b : digest) {
        hex += kDigits[b >> 4];
        hex += kDigits[b & 15];
    }
    return hex;
}

std::string fakeBytes(size_t size, uint32_t seed, double compressible)
{
    std::string out(size, '\0');
    uint32_t x = seed * 2654435761u + 1;
    const size_t block = 4096;
    for (size_t at = 0; at < size; at += block) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        const bool repeat = static_cast<double>(x % 1000) < compressible * 1000;
        for (size_t i = at; i < std::min(size, at + block); ++i) {
            if (repeat) {
                out[i] = static_cast<char>("PortalLauncher "[i % 15]);
            } else {
                x ^= x << 13;
                x ^= x >> 17;
                x ^= x << 5;
                out[i] = static_cast<char>(x & 0xFF);
            }
        }
    }
    return out;
}

void build(FakeRelease& r, const ZipStyle& style)
{
    r.manifest.clear();
    if (r.zipName.empty())
        r.zipName = "PortalLauncher-Windows-MSVC-" + r.version + ".zip";
    std::string zip;
    std::string directory;
    std::string manifestFiles;
    uint64_t entries = 0;
    for (auto& f : r.files) {
        const uint32_t crc =
            static_cast<uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(f.data.data()), static_cast<uInt>(f.data.size())));
        const std::string packed = f.store ? f.data : deflateRaw(f.data, style.level);
        const uint16_t method = f.store ? 0 : 8;
        const uint64_t offset = zip.size();
        const uint16_t flags = static_cast<uint16_t>(0x0800 | (style.dataDescriptors ? 0x0008 : 0));
        const uint16_t extraLength = style.zip64 ? 20 : 0;
        le32(zip, 0x04034B50);
        le16(zip, style.zip64 ? 45 : 20);
        le16(zip, flags);
        le16(zip, method);
        le16(zip, 0);
        le16(zip, 0x21);
        le32(zip, style.dataDescriptors ? 0 : crc);
        const uint32_t smallC = style.zip64 ? 0xFFFFFFFFu : style.dataDescriptors ? 0 : static_cast<uint32_t>(packed.size());
        const uint32_t smallU = style.zip64 ? 0xFFFFFFFFu : style.dataDescriptors ? 0 : static_cast<uint32_t>(f.data.size());
        le32(zip, smallC);
        le32(zip, smallU);
        le16(zip, static_cast<uint32_t>(f.path.size()));
        le16(zip, extraLength);
        zip += f.path;
        if (style.zip64) {
            le16(zip, 1);
            le16(zip, 16);
            le64(zip, f.data.size());
            le64(zip, packed.size());
        }
        const uint64_t data = zip.size();
        f.dataOffset = data;
        f.packedSize = packed.size();
        zip += packed;
        if (style.dataDescriptors) {
            le32(zip, 0x08074B50);
            le32(zip, crc);
            if (style.zip64) {
                le64(zip, packed.size());
                le64(zip, f.data.size());
            } else {
                le32(zip, static_cast<uint32_t>(packed.size()));
                le32(zip, static_cast<uint32_t>(f.data.size()));
            }
        }
        le32(directory, 0x02014B50);
        le16(directory, 0x031E);
        le16(directory, style.zip64 ? 45 : 20);
        le16(directory, flags);
        le16(directory, method);
        le16(directory, 0);
        le16(directory, 0x21);
        le32(directory, crc);
        le32(directory, style.zip64 ? 0xFFFFFFFFu : static_cast<uint32_t>(packed.size()));
        le32(directory, style.zip64 ? 0xFFFFFFFFu : static_cast<uint32_t>(f.data.size()));
        le16(directory, static_cast<uint32_t>(f.path.size()));
        le16(directory, style.zip64 ? 28 : 0);
        le16(directory, 0);
        le16(directory, 0);
        le16(directory, 0);
        le32(directory, 0);
        le32(directory, style.zip64 ? 0xFFFFFFFFu : static_cast<uint32_t>(offset));
        directory += f.path;
        if (style.zip64) {
            le16(directory, 1);
            le16(directory, 24);
            le64(directory, f.data.size());
            le64(directory, packed.size());
            le64(directory, offset);
        }
        ++entries;
        if (!manifestFiles.empty())
            manifestFiles += ",";
        manifestFiles += "{\"path\":\"" + escape(f.path) + "\",\"size\":" + std::to_string(f.data.size()) + ",\"sha256\":\"" +
                         sha256Hex(f.data) + "\",\"offset\":" + std::to_string(offset) + ",\"data\":" + std::to_string(data) +
                         ",\"csize\":" + std::to_string(packed.size()) + ",\"method\":" + std::to_string(method) + "}";
    }
    const uint64_t directoryOffset = zip.size();
    zip += directory;
    if (style.zip64) {
        const uint64_t recordAt = zip.size();
        le32(zip, 0x06064B50);
        le64(zip, 44);
        le16(zip, 45);
        le16(zip, 45);
        le32(zip, 0);
        le32(zip, 0);
        le64(zip, entries);
        le64(zip, entries);
        le64(zip, directory.size());
        le64(zip, directoryOffset);
        le32(zip, 0x07064B50);
        le32(zip, 0);
        le64(zip, recordAt);
        le32(zip, 1);
    }
    le32(zip, 0x06054B50);
    le16(zip, 0);
    le16(zip, 0);
    le16(zip, style.zip64 ? 0xFFFF : static_cast<uint32_t>(entries));
    le16(zip, style.zip64 ? 0xFFFF : static_cast<uint32_t>(entries));
    le32(zip, style.zip64 ? 0xFFFFFFFFu : static_cast<uint32_t>(directory.size()));
    le32(zip, style.zip64 ? 0xFFFFFFFFu : static_cast<uint32_t>(directoryOffset));
    le16(zip, 0);
    r.zipSha = sha256Hex(zip);
    r.manifest = "{\"schema\":1,\"version\":\"" + r.version + "\",\"platform\":\"windows-x64\",\"published\":\"" + r.published +
                 "\",\"archive\":{\"name\":\"" + r.zipName + "\",\"size\":" + std::to_string(zip.size()) + ",\"sha256\":\"" + r.zipSha +
                 "\"},\"files\":[" + manifestFiles + "]}\n";
    r.manifestSha = sha256Hex(r.manifest);
    r.zip = std::make_shared<const std::string>(std::move(zip));
}

FakeRelease fromFiles(const std::string& version,
                      const std::string& zipName,
                      std::string zip,
                      std::string manifest,
                      const std::string& published)
{
    FakeRelease r;
    r.version = version;
    r.published = published;
    r.zipName = zipName;
    r.zipSha = sha256Hex(zip);
    r.manifest = std::move(manifest);
    r.manifestSha = sha256Hex(r.manifest);
    r.zip = std::make_shared<const std::string>(std::move(zip));
    return r;
}

void publish(Server& server, const FakeRelease& r)
{
    const std::string base = "/download/" + r.version + "/";
    const std::string blob = "/blob/" + r.version + "/";
    server.redirect(base + r.zipName, blob + r.zipName);
    server.put(blob + r.zipName, r.zip);
    if (r.withManifest) {
        server.redirect(base + "portal-files.json", blob + "portal-files.json");
        server.put(blob + "portal-files.json", r.manifest);
    }
}

std::string releaseList(const Server& server, const std::vector<const FakeRelease*>& releases)
{
    std::string out = "[";
    bool first = true;
    for (const FakeRelease* r : releases) {
        if (!first)
            out += ",";
        first = false;
        std::string body =
            (r->notes.empty() ? "Notes for " + r->version + "." : r->notes) +
            "\r\n\r\n<!--\r\n  Release notes go above this comment, in this order:\r\n  Everything below is generated by CI.\r\n-->\r\n\r\n"
            "## Download and install\r\n\r\nPick the one for your computer.\r\n\r\n<!--\r\n";
        if (r->withManifest && r->manifestSumInBody)
            body += "sha256 portal-files.json " + r->manifestSha + "\r\n";
        body += "sha256 " + r->zipName + " " + r->zipSha + "\r\n-->\r\n";
        const std::string base = server.url("/download/" + r->version + "/");
        out += "{\"tag_name\":\"" + r->version + "\",\"name\":\"Portal Launcher " + r->version +
               "\",\"draft\":" + (r->draft ? "true" : "false") + ",\"prerelease\":" + (r->prerelease ? "true" : "false") +
               ",\"published_at\":\"" + r->published + "\",\"html_url\":\"" + server.url("/releases/" + r->version) + "\",\"body\":\"" +
               escape(body) + "\",\"assets\":[";
        out += "{\"name\":\"" + r->zipName + "\",\"size\":" + std::to_string(r->zip->size()) + ",\"browser_download_url\":\"" + base +
               r->zipName + "\",\"digest\":\"sha256:" + (r->lyingDigest ? sha256Hex("not it") : r->zipSha) + "\"}";
        if (r->withManifest)
            out += ",{\"name\":\"portal-files.json\",\"size\":" + std::to_string(r->manifest.size()) + ",\"browser_download_url\":\"" +
                   base + "portal-files.json\"}";
        out += "]}";
    }
    out += "]";
    return out;
}

std::string latestFile(const FakeRelease& r)
{
    return r.version + "\nPortalLauncher-Setup-" + r.version + ".exe\n" + std::string(64, 'a') + "\nportal-files.json\n" + r.manifestSha +
           "\n";
}

}  // namespace portal::update::testing
