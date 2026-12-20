// SPDX-License-Identifier: GPL-3.0-only
// Fake releases for the tests and benchmarks: a zip written here (deflate or stored, with data descriptors and
// Zip64 fields when asked), its portal-files.json written independently of the engine's own code, and the release
// list GitHub would give, all served by the test server.
#pragma once

#include "server.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace portal::update::testing {

struct FakeFile {
    std::string path;
    std::string data;
    bool store = false;
    uint64_t dataOffset = 0;  ///< set by build(): where its bytes start in the zip
    uint64_t packedSize = 0;
};

struct ZipStyle {
    bool dataDescriptors = false;
    bool zip64 = false;
    int level = 6;
};

/// Who signs a release's portal-files.json: the tests' own keys (tests/keys/), one no engine knows, or no one.
enum class Signer { Primary, Backup, Stranger, None };

/// The hex of an ECDSA P-256 signature, r || s, of these bytes' SHA-256, as release.yml makes it.
std::string signManifest(const std::string& bytes, Signer signer);

struct FakeRelease {
    std::string version;
    std::string published;  ///< ISO 8601; newer sorts first
    bool prerelease = false;
    bool draft = false;
    bool withManifest = true;  ///< false: a release from before portal-files.json
    bool manifestSumInBody = true;
    bool lyingDigest = false;  ///< GitHub's digest of the zip disagrees with the body
    Signer signer = Signer::Primary;
    std::string signature;  ///< portal-files.json.sig as served, when set; else signed by `signer` when published
    std::string notes;
    std::vector<FakeFile> files;
    std::string zipName;
    std::shared_ptr<const std::string> zip;
    std::string manifest;  ///< portal-files.json
    std::string zipSha, manifestSha;
};

std::string sha256Hex(const std::string& bytes);

/// Bytes that look like a program's: `compressible` of them repeat, the rest are noise.
std::string fakeBytes(size_t size, uint32_t seed, double compressible = 0.6);

/// Writes the zip and the manifest for a release's files.
void build(FakeRelease& release, const ZipStyle& style = {});

/// A release from a zip and a manifest made elsewhere (the benchmarks' real releases).
FakeRelease fromFiles(const std::string& version,
                      const std::string& zipName,
                      std::string zip,
                      std::string manifest,
                      const std::string& published);

/// Serves a release as GitHub does: /download/<v>/<name> redirects to /blob/<v>/<name>.
void publish(Server& server, const FakeRelease& release);

/// GitHub's answer to releases?per_page=40 for these releases.
std::string releaseList(const Server& server, const std::vector<const FakeRelease*>& releases);

/// portal-latest.txt for a release.
std::string latestFile(const FakeRelease& release);

}  // namespace portal::update::testing
