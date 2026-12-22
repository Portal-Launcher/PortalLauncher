// SPDX-License-Identifier: GPL-3.0-only
// What vouches for a release: Portal's signature on its portal-files.json, or, for a release from before there were
// signatures, its zip's sha256 on the list below, which this engine carries for ever.
#include "engine.h"
#include "internal.h"
#include "manifest-keys.h"

#include <bcrypt.h>

#include <array>
#include <cstring>

#if defined(PORTAL_UPDATE_REQUIRE_REAL_KEYS) && !defined(PORTAL_UPDATE_TEST_HOOKS)  // the tests' own build of the engine is never published
#if defined(PORTAL_UPDATE_TEST_KEYS)
#error "PORTAL_UPDATE_REQUIRE_REAL_KEYS and PORTAL_UPDATE_TEST_KEYS cannot go together"
#endif
static_assert(!portal::update::detail::kTestManifestKeys,
              "The engine holds the tests' own manifest keys, whose private halves are in the repository: put Portal's "
              "own back (git checkout bd3e3b084 -- libraries/portal-update/src/manifest-keys.h), never make new ones");
#endif

namespace portal::update::detail {

namespace {

constexpr char lowerHex(char c)
{
    return c >= 'A' && c <= 'F' ? static_cast<char>(c - 'A' + 'a') : c;
}

constexpr bool sameKey(std::string_view a, std::string_view b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (lowerHex(a[i]) != lowerHex(b[i]))
            return false;
    }
    return true;
}

/// Whether any key the engine holds is one of the tests' keys, whose private halves are in the repository.
constexpr bool holdsATestKey()
{
    for (const auto key : kManifestKeys) {
        for (const auto test : kTestKeys) {
            if (sameKey(key, test))
                return true;
        }
    }
    return false;
}

// The flag says which keys these are, and the keys must agree: a kTestManifestKeys set to false by hand, with the
// tests' keys still there, would make a program to publish trust keys anyone can sign with.
static_assert(kTestManifestKeys || !holdsATestKey(),
              "kTestManifestKeys is false, but kManifestKeys holds one of the tests' own keys (kTestKeys, tests/keys/), whose "
              "private halves are in the repository: put Portal's own back (bd3e3b084), never edit the flag by hand");
static_assert(!kTestManifestKeys || (sameKey(kManifestKeys[0], kTestKeys[0]) && sameKey(kManifestKeys[1], kTestKeys[1])),
              "kTestManifestKeys is true, so kManifestKeys must be the tests' own keys");

BCRYPT_ALG_HANDLE ecdsa()
{
    static const BCRYPT_ALG_HANDLE handle = [] {
        BCRYPT_ALG_HANDLE h = nullptr;
        if (BCryptOpenAlgorithmProvider(&h, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) != 0)
            h = nullptr;
        return h;
    }();
    return handle;
}

bool hexBytes(std::string_view hex, uint8_t* out, size_t size)
{
    if (hex.size() != size * 2)
        return false;
    for (size_t i = 0; i < size; ++i) {
        unsigned v = 0;
        for (const char c : hex.substr(i * 2, 2)) {
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f')
                v |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                v |= static_cast<unsigned>(c - 'A' + 10);
            else
                return false;
        }
        out[i] = static_cast<uint8_t>(v);
    }
    return true;
}

/// One ECDSA P-256 signature, r || s, of a SHA-256, by one public key, X || Y in hex.
bool verifiedBy(const Digest& hash, const std::array<uint8_t, 64>& signature, std::string_view key)
{
    std::array<uint8_t, sizeof(BCRYPT_ECCKEY_BLOB) + 64> blob{};
    const BCRYPT_ECCKEY_BLOB header{ BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32 };
    std::memcpy(blob.data(), &header, sizeof header);
    if (!ecdsa() || !hexBytes(key, blob.data() + sizeof header, 64))
        return false;
    BCRYPT_KEY_HANDLE handle = nullptr;
    if (BCryptImportKeyPair(ecdsa(), nullptr, BCRYPT_ECCPUBLIC_BLOB, &handle, blob.data(), static_cast<ULONG>(blob.size()), 0) != 0)
        return false;
    const NTSTATUS status = BCryptVerifySignature(handle, nullptr, const_cast<uint8_t*>(hash.data()), static_cast<ULONG>(hash.size()),
                                                  const_cast<uint8_t*>(signature.data()), static_cast<ULONG>(signature.size()), 0);
    BCryptDestroyKey(handle);
    return status == 0;
}

/// A release from before portal-files.json was signed: its tag, and its zip's size and sha256, as GitHub has them.
struct Unsigned {
    std::string_view version;
    uint64_t size;
    std::string_view sha256;
};

// Read from Portal's GitHub releases in December 2026: every Windows zip that was ever published. Nothing is ever
// added: every release from 2.2.0 on is signed.
constexpr std::array<Unsigned, 15> kUnsigned{ {
    { "2.1.2", 155304014, "109ab64646324dbd73210c8c300439a6f2f5b9ee331af7f6425e3963fd3c025f" },
    { "2.1.1", 154338267, "74867701ded218f257a2663a245af9014bd14b3e31149941725a14e36844a7e7" },
    { "2.1.0", 154332837, "13a7b47e2a55ecc59d2d9d2d78140291c8c60b3abdac680e6a02d3f0d7e797a7" },
    { "2.0.2", 152019153, "d9f56ef4a9cf7500f071ea6bd6a80f59b8b2e178af6d1a22fa92743c9d3f05ce" },
    { "2.0.1", 152014744, "bfd07ccddbfce1966261076672b27a700d02780b54cf30934ac4d49501bcd93a" },
    { "2.0.0", 151901286, "47e787cdfb1f8be3ff060a1eba34799be81801defeb26dd4e0e1a1c5e906bfb9" },
    { "1.0.8", 25659695, "d60256d8aa81961b1339d72d3b47693dd11bf4de871ee226b8c94f1602d505af" },
    { "1.0.7", 25657263, "ad6d48d9099e7c6e9eb8ca07db93fb94c0ec1f37193404772535f53e5724eae4" },
    { "1.0.6", 25654918, "c5237ef600bddc43e4dc4ffbf33ab9412d903a526ba5c6548ea8ddca720ebf68" },
    { "1.0.5", 24387955, "03e3b82cd79df7d7db49193cdf51c7b4648ffa43b5746c08f5401f1e18f0f89f" },
    { "1.0.4", 24387467, "57d3368deff1832bbd547ae16c4447ef12d17019ab7035abb9ec49bf4c5eae7e" },
    { "1.0.3", 24381292, "a883e09af9e59857dc25edec748b78c5239a369071b3b47863a9519eec656338" },
    { "1.0.2", 24354178, "61a8cdfee0369321d80d272b5bfdff7d34b985900fc55239ab06f11f4a3514cc" },
    { "1.0.1", 20898782, "96658651653bedb6eacb56fcdc415bda0cbaa8a12f1cea595d7c21a4cf350efc" },
    { "1.0.0", 20811249, "aa4c9594616dde6e3afc876dcb8b3a53b909ac856278eab1941ce4aaf144edab" },
} };

}  // namespace

std::array<std::string_view, 2> manifestKeys()
{
#ifdef PORTAL_UPDATE_TEST_KEYS
    return { kTestKeys[0], kTestKeys[1] };
#else
    return { kManifestKeys[0], kManifestKeys[1] };
#endif
}

bool signedByPortal(std::string_view manifest, std::string_view signatures)
{
    // one or more lines, each the hex of a signature, r || s, of the SHA-256 of the manifest's exact bytes
    const Digest hash = sha256(manifest.data(), manifest.size());
    const auto keys = manifestKeys();
    int lines = 0;
    while (!signatures.empty() && lines < 8) {
        const size_t newline = signatures.find('\n');
        std::string_view line = signatures.substr(0, newline);
        signatures = newline == std::string_view::npos ? std::string_view() : signatures.substr(newline + 1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.remove_suffix(1);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
            line.remove_prefix(1);
        if (line.empty())
            continue;
        ++lines;
        std::array<uint8_t, 64> signature{};
        if (!hexBytes(line, signature.data(), signature.size()))
            continue;
        for (const auto key : keys) {
            if (verifiedBy(hash, signature, key))
                return true;
        }
    }
    return false;
}

bool knownUnsignedRelease(std::string_view version, uint64_t size, std::string_view sha256Hex)
{
#ifdef PORTAL_UPDATE_TEST_KEYS
    // a test build of a program, against fake releases: theirs are not the zips Portal published
    if (!testHooks().onlyKnownUnsigned.load())
        return true;
#endif
    if (testHooks().anyUnsignedRelease.load())
        return true;
    for (const auto& r : kUnsigned) {
        if (r.version == version && r.size == size && r.sha256 == sha256Hex)
            return true;
    }
    return false;
}

}  // namespace portal::update::detail

namespace portal::update {

std::expected<void, Error> vouchedFor(const FetchedArchive& archive, std::string_view manifest, std::string_view signatures)
{
    const auto refused = [](std::string_view message, std::string detail) {
        return std::unexpected(Error{ std::string(codes::untrusted), std::string(message), false, std::move(detail) });
    };
    detail::Digest probe{};
    if (!detail::fromHex(archive.sha256, probe))
        return refused("The download could not be checked, so Portal will not install it.", "sha256");
    const std::string sha = detail::toHex(probe);
    if (manifest.empty() && signatures.empty()) {
        if (detail::knownUnsignedRelease(archive.version, archive.size, sha))
            return {};
        return refused("This version is not signed by Portal, so it was not installed.", "no signature");
    }
    if (!detail::signedByPortal(manifest, signatures))
        return refused("This version is not signed by Portal, so it was not installed.", "signature");

    std::string version, name, published;
    uint64_t size = 0;
    if (const auto doc = json::parse(manifest, nullptr, json::kManifestValues)) {
        if (const auto newer = detail::newerSchema(*doc)) {
            version = newer->version;
            name = newer->archiveName;
            size = newer->archiveSize;
            published = newer->archiveSha256;
        } else if (const auto read = detail::parseManifest(*doc)) {
            version = read->version;
            name = read->archiveName;
            size = read->archiveSize;
            published = read->archiveSha256;
        }
    }
    if (version.empty())
        return refused("This version's file list could not be read, so it was not installed.", "file list");
    // a list signed for another version is no word on this one
    if (version != archive.version)
        return refused("This version's file list is another version's, so it was not installed.", "version");
    if (name != archive.name || size != archive.size || published != sha)
        return refused("The download is not the one that was published, so it was not installed.", "archive");
    return {};
}

}  // namespace portal::update
