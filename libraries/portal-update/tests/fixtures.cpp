// SPDX-License-Identifier: GPL-3.0-only
#include "fixtures.h"

#include <windows.h>

#include <bcrypt.h>
#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string_view>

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

namespace {

struct TestKey {
    const char* d;   ///< the private key
    const char* xy;  ///< the public key, X || Y
};

// tests/keys/primary.pem, backup.pem and stranger.pem: manifest-keys.h's kTestKeys are the first two
constexpr TestKey kKeys[3] = {
    { "b86a25c271cfa84b5f474b0b55111716316e8449e4f27f1bf745850fdcc14a0e",
      "1ea559360dfecd7769b53839a7292f5f9aa3da3cae0e4b28128f2dac4f183d9f62e86bf6023cd4920089d549eff18b1fa694a70982573c5555a4ea3c49b2333d" },
    { "7739abb9d57f1f08d902e8e3d2c05b86c6a9ec32b480aa3e6dd57a77cfdeb3db",
      "be36a9cdb571e30405a94bdf4288a0ed3b09888be5244d152827e211c02857563de01b66925534bd4d53e8361d1144f6aedffa58fad63c20d5242685db49e617" },
    { "8880e233ffa5da1d757aca912be81ae96997cf72e683d2f080b489dc960fa0fc",
      "ac91a4e938424c5a4605c5902ea91f095aef657dfbbbd0a7072a5bbc3ba722c06f77fd3e8f42ccc1ce5d73b00de488e1fad692aa3b7bab8f455cb43ea68fd4e8" },
};

void unhex(std::string_view hex, uint8_t* out)
{
    const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    for (size_t i = 0; i < hex.size() / 2; ++i)
        out[i] = static_cast<uint8_t>(digit(hex[2 * i]) * 16 + digit(hex[2 * i + 1]));
}

}  // namespace

std::string signManifest(const std::string& bytes, Signer signer)
{
    const TestKey& k = kKeys[signer == Signer::Backup ? 1 : signer == Signer::Stranger ? 2 : 0];
    uint8_t blob[sizeof(BCRYPT_ECCKEY_BLOB) + 96]{};
    const BCRYPT_ECCKEY_BLOB header{ BCRYPT_ECDSA_PRIVATE_P256_MAGIC, 32 };
    std::memcpy(blob, &header, sizeof header);
    unhex(k.xy, blob + sizeof header);
    unhex(k.d, blob + sizeof header + 64);
    BCRYPT_KEY_HANDLE key = nullptr;
    if (BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, nullptr, BCRYPT_ECCPRIVATE_BLOB, &key, blob, sizeof blob, 0) != 0)
        throw std::runtime_error("the test key would not import");
    uint8_t digest[32];
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),
               static_cast<ULONG>(bytes.size()), digest, sizeof digest);
    uint8_t signature[64];
    ULONG got = 0;
    const NTSTATUS status = BCryptSignHash(key, nullptr, digest, sizeof digest, signature, sizeof signature, &got, 0);
    BCryptDestroyKey(key);
    if (status != 0 || got != sizeof signature)
        throw std::runtime_error("the test key would not sign");
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string hex;
    for (const uint8_t b : signature) {
        hex += kDigits[b >> 4];
        hex += kDigits[b & 15];
    }
    return hex;
}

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
        if (!r.signature.empty() || r.signer != Signer::None) {
            server.redirect(base + "portal-files.json.sig", blob + "portal-files.json.sig");
            server.put(blob + "portal-files.json.sig", r.signature.empty() ? signManifest(r.manifest, r.signer) + "\n" : r.signature);
        }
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
