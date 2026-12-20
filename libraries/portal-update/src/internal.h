// SPDX-License-Identifier: GPL-3.0-only
// What the engine's parts share: errors, the manifest model, the rules for paths, a plan's file lists, and the
// names of the files the engine keeps for itself.
#pragma once

#include "hash.h"
#include "json.h"
#include "portal/update.h"

#include <array>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace portal::update::detail {

namespace fs = std::filesystem;

// ---- errors ----

inline std::unexpected<Error> failure(std::string_view code, std::string message, bool retry = false, std::string detail = {})
{
    return std::unexpected(Error{ std::string(code), std::move(message), retry, std::move(detail) });
}

/// The words for a file that could not be written or moved, from its Windows error.
std::unexpected<Error> diskFailure(uint32_t windowsError, std::string_view relativePath, std::string_view doing);

// ---- names the engine keeps for itself, inside the install folder ----

inline constexpr std::string_view kStateFile = "portal-install.json";
inline constexpr std::string_view kWorkDir = ".portal-update";   // staging, backups, the apply journal, the lock
inline constexpr std::string_view kLegacyList = "manifest.txt";  // the file list the zips before 2.2.0 carry
inline constexpr std::string_view kLauncherExe = "portallauncher.exe";
inline constexpr std::string_view kManifestAsset = "portal-files.json";
inline constexpr std::string_view kSignatureAsset = "portal-files.json.sig";
/// Beside a staging folder's archive.part when plan() fetched the whole zip (a server that refuses ranges): its sha256.
inline constexpr std::string_view kWholeMarker = "whole.sha256";
inline constexpr int kSchema = 1;
inline constexpr std::string_view kPlatform = "windows-x64";

// ---- paths ----

/// Why a manifest path is refused, or empty when it is fine. The same rules as .github/scripts/portal-files.py.
std::string_view unsafeReason(std::string_view path);

/// The path as Windows compares names: case folded. Two paths with the same key are the same file.
std::string pathKey(std::string_view path);

/// A manifest path under a folder.
fs::path under(const fs::path& dir, std::string_view relative);

/// Whether a version string can name a folder and a URL part: digits, letters, '.', '+' and '-'.
bool validVersion(std::string_view version);

// ---- manifests ----

struct FileEntry {
    std::string path;
    std::string key;  ///< pathKey(path)
    uint64_t size = 0;
    uint64_t offset = 0;  ///< the local file header
    uint64_t data = 0;    ///< the first compressed byte; 0 until known for a release without a manifest
    uint64_t csize = 0;
    uint32_t crc = 0;  ///< from the zip; only a release without a manifest has it
    uint8_t method = 0;
    bool hasSha = false;
    Digest sha{};
};

struct Manifest {
    std::string version;
    std::string published;
    std::string archiveName;
    uint64_t archiveSize = 0;
    std::string archiveSha256;
    std::vector<FileEntry> files;  ///< in archive order
    bool legacy = false;           ///< made from a zip's own directory, not from a portal-files.json

    uint64_t installBytes() const noexcept;
};

/// Reads and checks portal-files.json (or the manifest part of portal-install.json): every path, every offset.
/// `ownFile` is for the engine's own files (a staging folder's plan), where a release without a manifest is
/// written with each file's CRC-32 in place of a sha256 it does not have yet.
std::expected<Manifest, Error> parseManifest(const json::Value& doc, bool ownFile = false);
std::expected<Manifest, Error> parseManifest(std::string_view text);

/// What every schema of portal-files.json keeps, for ever: its version and its zip. Set only for a manifest whose
/// `schema` is newer than this engine reads, which is then installed from its whole zip, checked by this sum.
struct NewerManifest {
    std::string version, archiveName, archiveSha256;
    uint64_t archiveSize = 0;
};
std::optional<NewerManifest> newerSchema(const json::Value& doc);

/// The two public keys a manifest may be signed with (manifest-keys.h; the tests' own in a test build).
std::array<std::string_view, 2> manifestKeys();
/// Whether `signatures` (portal-files.json.sig) holds a signature of these exact bytes by one of Portal's keys.
bool signedByPortal(std::string_view manifest, std::string_view signatures);
/// A release from before signatures, on the list this engine carries: by its tag, its zip's size and sha256.
bool knownUnsignedRelease(std::string_view version, uint64_t size, std::string_view sha256Hex);

/// A release's tag: x.y.z, numbers, with an optional "-suffix" for a pre-release. Not "installer", nor "latest".
bool releaseVersion(std::string_view version);

/// The manifest as portal-files.json writes it.
json::Value manifestJson(const Manifest& manifest);

/// The zip's end record, from the last bytes of the archive.
struct ZipEnd {
    uint64_t directoryOffset = 0;
    uint64_t directorySize = 0;
    uint64_t entries = 0;
};
std::optional<ZipEnd> findZipEnd(std::span<const uint8_t> tail, uint64_t tailOffset, uint64_t archiveSize);

/// The files a zip's central directory lists, for a release with no manifest: no sha256 and no `data` yet.
std::expected<Manifest, Error> manifestFromDirectory(std::span<const uint8_t> directory, const ZipEnd& end, uint64_t archiveSize);

/// Where an entry's compressed bytes start, from its local header. 0 when the header is not one.
uint64_t dataOffsetFromLocalHeader(std::span<const uint8_t> header, uint64_t offset, std::string_view expectedPath);

/// The list of files in a manifest.txt of a release zip before 2.2.0, safe paths only.
std::vector<std::string> parseLegacyList(std::string_view text);

// ---- the installed state, portal-install.json ----

struct IndexEntry {
    std::string path;
    uint64_t size = 0;
    uint64_t mtime = 0;
};

struct InstallState {
    Manifest manifest;
    std::string installedAt, by, channel;
    std::vector<IndexEntry> index;
};

std::optional<InstallState> readInstallState(const fs::path& installDir);
std::string installStateJson(const InstallState& state);

// ---- a plan ----

/// A run of archive bytes fetched with one request: [start, end).
struct Span {
    uint64_t start = 0, end = 0;
};

struct PlanData {
    std::string installDir;  ///< for checking a staging folder belongs to this install
    std::string from;        ///< the installed version, or empty
    Manifest target;
    std::vector<uint32_t> fetch;   ///< indexes into target.files, in archive order
    std::vector<IndexEntry> keep;  ///< files already right, as they were when checked
    std::vector<std::string> remove;
    std::vector<Span> spans;  ///< what stage() fetches
    std::string archiveUrl;
    std::string archiveSha256;  ///< checked over the whole zip when the release has no manifest
};

json::Value planJson(const PlanData& plan);
std::expected<PlanData, Error> parsePlan(const json::Value& doc);

/// Which bytes of the archive to fetch for these entries: neighbours joined, small gaps fetched across, and the
/// whole archive when that is most of it.
std::vector<Span> coalesce(const Manifest& target, const std::vector<uint32_t>& fetch, bool& whole);

}  // namespace portal::update::detail
