// SPDX-License-Identifier: GPL-3.0-only
// The manifest model: reading and checking portal-files.json, the rules every path must pass, a zip's own
// directory for releases without a manifest, the installed state and a staged plan.
#include "internal.h"
#include "win.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <unordered_set>

namespace portal::update::detail {

namespace {

constexpr uint64_t kMaxFiles = 200000;
static_assert(json::kManifestValues >= kMaxFiles * 32, "a manifest of kMaxFiles files must be readable");
constexpr uint64_t kMaxFileSize = uint64_t(1) << 40;
constexpr uint64_t kMaxArchiveSize = uint64_t(1) << 48;  // so no sum of two offsets in it can overflow
constexpr size_t kMaxPath = 1024;
constexpr uint64_t kLocalHeader = 30;

bool validUtf8(std::string_view s)
{
    size_t i = 0;
    while (i < s.size()) {
        const auto c = static_cast<unsigned char>(s[i]);
        size_t n = 0;
        uint32_t cp = 0;
        if (c < 0x80) {
            ++i;
            continue;
        } else if ((c & 0xE0) == 0xC0) {
            n = 1;
            cp = c & 0x1F;
        } else if ((c & 0xF0) == 0xE0) {
            n = 2;
            cp = c & 0x0F;
        } else if ((c & 0xF8) == 0xF0) {
            n = 3;
            cp = c & 0x07;
        } else {
            return false;
        }
        if (i + n >= s.size())
            return false;
        for (size_t k = 1; k <= n; ++k) {
            const auto d = static_cast<unsigned char>(s[i + k]);
            if ((d & 0xC0) != 0x80)
                return false;
            cp = (cp << 6) | (d & 0x3F);
        }
        if ((n == 1 && cp < 0x80) || (n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += n + 1;
    }
    return true;
}

char lowerAscii(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string lowerAscii(std::string_view s)
{
    std::string out(s);
    for (char& c : out)
        c = lowerAscii(c);
    return out;
}

bool deviceName(std::string_view segment)
{
    const std::string stem = lowerAscii(segment.substr(0, segment.find('.')));
    static constexpr std::array<std::string_view, 6> kPlain = { "con", "prn", "aux", "nul", "conin$", "conout$" };
    for (const auto name : kPlain) {
        if (stem == name)
            return true;
    }
    if (stem.size() >= 4 && (stem.starts_with("com") || stem.starts_with("lpt"))) {
        const std::string_view digit = std::string_view(stem).substr(3);
        if (digit.size() == 1 && digit[0] >= '0' && digit[0] <= '9')  // COM0 and LPT0 too
            return true;
        // COM¹, COM², COM³ are devices too
        if (digit == "\xC2\xB9" || digit == "\xC2\xB2" || digit == "\xC2\xB3")
            return true;
    }
    return false;
}

bool readU64(const json::Value& o, std::string_view key, uint64_t& out)
{
    const auto v = o.u64(key);
    if (!v)
        return false;
    out = *v;
    return true;
}

/// A path as it may go into an error's detail: cut short, and nothing a log could take for a control character.
std::string printable(std::string_view path)
{
    std::string out(path.substr(0, 200));
    for (char& c : out) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F)
            c = '?';
    }
    return out;
}

uint16_t le16(const uint8_t* p)
{
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t le32(const uint8_t* p)
{
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

uint64_t le64(const uint8_t* p)
{
    return uint64_t(le32(p)) | (uint64_t(le32(p + 4)) << 32);
}

/// The checks every list of files passes, whichever file it came from: paths, repeats, a file that is also a folder.
std::expected<void, Error> checkFiles(std::vector<FileEntry>& files, uint64_t archiveSize, bool needData)
{
    if (archiveSize > kMaxArchiveSize)
        return failure(codes::manifestBad, "This version's file list does not add up.", false, "archive size");
    std::unordered_set<std::string> keys;
    keys.reserve(files.size() * 2);
    for (auto& f : files) {
        if (const auto why = unsafeReason(f.path); !why.empty())
            return failure(codes::manifestUnsafe, "This version's file list names a file Portal will not write.", false,
                           std::string(why) + ": " + printable(f.path));
        f.key = pathKey(f.path);
        if (!keys.insert(f.key).second)
            return failure(codes::manifestUnsafe, "This version's file list names a file twice.", false, printable(f.path));
        if (f.method != 0 && f.method != 8)
            return failure(codes::manifestBad, "This version is packed in a way Portal cannot unpack.", false,
                           "method " + std::to_string(f.method));
        if (f.method == 0 && f.csize != f.size)
            return failure(codes::manifestBad, "This version's file list does not add up.", false, "stored size: " + f.path);
        if (f.size > kMaxFileSize || f.csize > archiveSize || f.offset >= archiveSize)
            return failure(codes::manifestBad, "This version's file list does not add up.", false, "size: " + f.path);
        if (needData || f.data) {
            if (f.data < f.offset + kLocalHeader + 1 || f.data - f.offset > kLocalHeader + 2 * 65535 || f.data + f.csize > archiveSize)
                return failure(codes::manifestBad, "This version's file list does not add up.", false, "offset: " + f.path);
        }
    }
    // a name cannot be a file and a folder at once
    for (const auto& f : files) {
        for (size_t slash = f.key.find('/'); slash != std::string::npos; slash = f.key.find('/', slash + 1)) {
            if (keys.contains(f.key.substr(0, slash)))
                return failure(codes::manifestUnsafe, "This version's file list names a file and a folder the same.", false, f.path);
        }
    }
    std::sort(files.begin(), files.end(), [](const FileEntry& a, const FileEntry& b) { return a.offset < b.offset; });
    for (size_t i = 1; i < files.size(); ++i) {
        const auto& a = files[i - 1];
        const uint64_t end = a.data ? a.data + a.csize : a.offset + kLocalHeader + a.csize;
        if (end > files[i].offset)
            return failure(codes::manifestBad, "This version's file list does not add up.", false, "overlap: " + files[i].path);
    }
    return {};
}

}  // namespace

std::unexpected<Error> diskFailure(uint32_t windowsError, std::string_view relativePath, std::string_view doing)
{
    std::string detail = win::describe(windowsError);
    if (!relativePath.empty())
        detail += ": " + std::string(relativePath);
    if (windowsError == ERROR_DISK_FULL || windowsError == ERROR_HANDLE_DISK_FULL)
        return failure(codes::diskFull, "There is not enough free space on the drive. Free some up and try again.", true, detail);
    if (win::isLockError(windowsError))
        return failure(codes::locked, "Another program is using one of Portal's files. Close it and try again.", true, detail);
    return failure(doing == "read" ? codes::diskRead : codes::diskWrite, "Portal could not " + std::string(doing) + " one of its files.",
                   true, detail);
}

uint64_t Manifest::installBytes() const noexcept
{
    uint64_t total = 0;
    for (const auto& f : files)
        total += f.size;
    return total;
}

std::string_view unsafeReason(std::string_view path)
{
    if (path.empty())
        return "empty";
    if (path.size() > kMaxPath)
        return "too long";
    if (!validUtf8(path))
        return "not UTF-8";
    if (path.find('\\') != std::string_view::npos || path.find(':') != std::string_view::npos)
        return "backslash or colon";
    if (path.front() == '/')
        return "absolute";
    for (const char c : path) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 32 || u == 127)
            return "control character";
        if (c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*')
            return "a character Windows refuses";
    }
    size_t start = 0;
    bool first = true;
    for (;;) {
        const size_t slash = path.find('/', start);
        const std::string_view segment = path.substr(start, slash == std::string_view::npos ? std::string_view::npos : slash - start);
        if (segment.empty() || segment == "." || segment == "..")
            return "an empty, '.' or '..' segment";
        if (segment.back() == '.' || segment.back() == ' ')
            return "a segment ending in a dot or space";
        if (deviceName(segment))
            return "a Windows device name";
        // an 8.3 short name ("PORTAL~1.JSO") can be another file's second name on a drive that keeps them
        for (size_t tilde = segment.find('~'); tilde != std::string_view::npos; tilde = segment.find('~', tilde + 1)) {
            if (tilde + 1 < segment.size() && segment[tilde + 1] >= '0' && segment[tilde + 1] <= '9')
                return "a short (8.3) name";
        }
        if (first) {
            const std::string lower = lowerAscii(segment);
            if (lower == kStateFile || lower == kWorkDir)
                return "a name the engine keeps for itself";
            // the installer's own copy, which it keeps beside Portal for Windows' Modify and Uninstall
            if (lower == "portallauncherinstaller.exe")
                return "the installer's own name";
            first = false;
        }
        if (slash == std::string_view::npos)
            break;
        start = slash + 1;
    }
    return {};
}

std::string pathKey(std::string_view path)
{
    bool ascii = true;
    for (const char c : path)
        ascii = ascii && static_cast<unsigned char>(c) < 0x80;
    if (ascii)
        return lowerAscii(path);
    std::wstring wide = win::widen(path);
    CharLowerBuffW(wide.data(), static_cast<DWORD>(wide.size()));
    return win::narrow(wide);
}

fs::path under(const fs::path& dir, std::string_view relative)
{
    fs::path p(win::widen(relative));
    p.make_preferred();
    return dir / p;
}

bool validVersion(std::string_view version)
{
    if (version.empty() || version.size() > 64 || version == "." || version == "..")
        return false;
    for (const char c : version) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '+' || c == '-';
        if (!ok)
            return false;
    }
    return version.back() != '.';
}

std::expected<Manifest, Error> parseManifest(const json::Value& doc, bool ownFile)
{
    const auto bad = [](std::string detail) {
        return failure(codes::manifestBad, "This version's file list could not be read.", false, std::move(detail));
    };
    if (!doc.isObject())
        return bad("not an object");
    uint64_t schema = 0;
    if (!readU64(doc, "schema", schema) || schema != kSchema)
        return bad("schema");
    if (doc.str("platform") != kPlatform)
        return bad("platform");
    Manifest m;
    m.legacy = ownFile && doc.flag("legacy").value_or(false);
    m.version = std::string(doc.str("version").value_or(""));
    if (!validVersion(m.version))
        return bad("version");
    m.published = std::string(doc.str("published").value_or(""));
    const json::Value* archive = doc.find("archive");
    if (!archive || !archive->isObject())
        return bad("archive");
    m.archiveName = std::string(archive->str("name").value_or(""));
    m.archiveSha256 = std::string(archive->str("sha256").value_or(""));
    Digest probe{};
    if (m.archiveName.empty() || m.archiveName.size() > 255 || !unsafeReason(m.archiveName).empty() ||
        m.archiveName.find('/') != std::string::npos || !readU64(*archive, "size", m.archiveSize) || m.archiveSize == 0 ||
        m.archiveSize > kMaxArchiveSize || !fromHex(m.archiveSha256, probe))
        return bad("archive");
    m.archiveSha256 = toHex(probe);  // one spelling, whichever case it was written in
    const json::Value* files = doc.find("files");
    if (!files || !files->isArray() || files->array.empty() || files->array.size() > kMaxFiles)
        return bad("files");
    m.files.reserve(files->array.size());
    for (const auto& item : files->array) {
        if (!item.isObject())
            return bad("file");
        FileEntry f;
        f.path = std::string(item.str("path").value_or(""));
        uint64_t method = 99;
        if (!readU64(item, "size", f.size) || !readU64(item, "offset", f.offset) || !readU64(item, "data", f.data) ||
            !readU64(item, "csize", f.csize) || !readU64(item, "method", method) || method > 255)
            return bad("fields of " + f.path.substr(0, 200));
        f.method = static_cast<uint8_t>(method);
        if (const auto sha = item.str("sha256")) {
            if (!fromHex(*sha, f.sha))
                return bad("sha256 of " + f.path.substr(0, 200));
            f.hasSha = true;
        } else if (m.legacy) {
            uint64_t crc = 0;
            if (!readU64(item, "crc32", crc) || crc > 0xFFFFFFFFu)
                return bad("crc32 of " + f.path.substr(0, 200));
            f.crc = static_cast<uint32_t>(crc);
        } else {
            return bad("sha256 of " + f.path.substr(0, 200));
        }
        m.files.push_back(std::move(f));
    }
    // a release's own manifest always says where each file's data starts; the engine's own files may not know
    if (auto checked = checkFiles(m.files, m.archiveSize, !ownFile); !checked)
        return std::unexpected(checked.error());
    return m;
}

std::optional<NewerManifest> newerSchema(const json::Value& doc)
{
    uint64_t schema = 0;
    if (!doc.isObject() || !readU64(doc, "schema", schema) || schema <= static_cast<uint64_t>(kSchema))
        return std::nullopt;
    if (const auto platform = doc.str("platform"); platform && *platform != kPlatform)
        return std::nullopt;
    const json::Value* archive = doc.find("archive");
    if (!archive || !archive->isObject())
        return std::nullopt;
    NewerManifest m;
    m.version = std::string(doc.str("version").value_or(""));
    m.archiveName = std::string(archive->str("name").value_or(""));
    m.archiveSha256 = std::string(archive->str("sha256").value_or(""));
    Digest probe{};
    if (!validVersion(m.version) || m.archiveName.empty() || m.archiveName.size() > 255 || !unsafeReason(m.archiveName).empty() ||
        m.archiveName.find('/') != std::string::npos || !readU64(*archive, "size", m.archiveSize) || m.archiveSize == 0 ||
        m.archiveSize > kMaxArchiveSize || !fromHex(m.archiveSha256, probe))
        return std::nullopt;
    m.archiveSha256 = toHex(probe);
    return m;
}

bool releaseVersion(std::string_view version)
{
    if (version.size() > 64)
        return false;
    const size_t dash = version.find('-');
    const std::string_view core = version.substr(0, dash);
    int parts = 0;
    for (size_t at = 0; at <= core.size(); ++parts) {
        const size_t dot = std::min(core.find('.', at), core.size());
        const std::string_view part = core.substr(at, dot - at);
        if (part.empty() || part.size() > 9 || !std::all_of(part.begin(), part.end(), [](char c) { return c >= '0' && c <= '9'; }))
            return false;
        at = dot + 1;
    }
    if (parts != 3)
        return false;
    if (dash == std::string_view::npos)
        return true;
    const std::string_view suffix = version.substr(dash + 1);
    return !suffix.empty() && validVersion(suffix) && suffix.find("..") == std::string_view::npos;
}

std::expected<Manifest, Error> parseManifest(std::string_view text)
{
    std::string why;
    const auto doc = json::parse(text, &why, json::kManifestValues);
    if (!doc)
        return failure(codes::manifestBad, "This version's file list could not be read.", false, why);
    return parseManifest(*doc, false);
}

json::Value manifestJson(const Manifest& m)
{
    using json::Value;
    Value doc = Value::newObject();
    doc.set("schema", Value::of(kSchema));
    doc.set("version", Value::of(m.version));
    doc.set("platform", Value::of(std::string(kPlatform)));
    doc.set("published", Value::of(m.published));
    if (m.legacy)
        doc.set("legacy", Value::of(true));
    Value& archive = doc.set("archive", Value::newObject());
    archive.set("name", Value::of(m.archiveName));
    archive.set("size", Value::of(m.archiveSize));
    archive.set("sha256", Value::of(m.archiveSha256));
    Value& files = doc.set("files", Value::newArray());
    files.array.reserve(m.files.size());
    for (const auto& f : m.files) {
        Value& e = files.push(Value::newObject());
        e.set("path", Value::of(f.path));
        e.set("size", Value::of(f.size));
        if (f.hasSha)
            e.set("sha256", Value::of(toHex(f.sha)));
        else
            e.set("crc32", Value::of(uint64_t(f.crc)));
        e.set("offset", Value::of(f.offset));
        e.set("data", Value::of(f.data));
        e.set("csize", Value::of(f.csize));
        e.set("method", Value::of(uint64_t(f.method)));
    }
    return doc;
}

std::optional<ZipEnd> findZipEnd(std::span<const uint8_t> tail, uint64_t tailOffset, uint64_t archiveSize)
{
    if (tail.size() < 22)
        return std::nullopt;
    for (size_t pos = tail.size() - 22;; --pos) {
        const uint8_t* p = tail.data() + pos;
        if (le32(p) == 0x06054B50 && pos + 22 + le16(p + 20) == tail.size()) {
            ZipEnd end;
            end.entries = le16(p + 10);
            end.directorySize = le32(p + 12);
            end.directoryOffset = le32(p + 16);
            const bool zip64 = end.entries == 0xFFFF || end.directorySize == 0xFFFFFFFFu || end.directoryOffset == 0xFFFFFFFFu;
            if (zip64) {
                if (pos < 20 || le32(p - 20) != 0x07064B50)
                    return std::nullopt;
                const uint64_t recordAt = le64(p - 20 + 8);
                if (recordAt < tailOffset || recordAt - tailOffset + 56 > tail.size())
                    return std::nullopt;
                const uint8_t* r = tail.data() + (recordAt - tailOffset);
                if (le32(r) != 0x06064B50)
                    return std::nullopt;
                end.entries = le64(r + 32);
                end.directorySize = le64(r + 40);
                end.directoryOffset = le64(r + 48);
            }
            if (end.directoryOffset > archiveSize || end.directorySize > archiveSize - end.directoryOffset)
                return std::nullopt;
            return end;
        }
        if (pos == 0)
            return std::nullopt;
    }
}

std::expected<Manifest, Error> manifestFromDirectory(std::span<const uint8_t> dir, const ZipEnd& end, uint64_t archiveSize)
{
    const auto bad = [](std::string detail) {
        return failure(codes::manifestBad, "This version's zip could not be read.", false, std::move(detail));
    };
    if (end.entries > kMaxFiles)
        return bad("too many entries");
    Manifest m;
    m.legacy = true;
    m.archiveSize = archiveSize;
    size_t at = 0;
    for (uint64_t n = 0; n < end.entries; ++n) {
        if (at + 46 > dir.size() || le32(dir.data() + at) != 0x02014B50)
            return bad("directory entry " + std::to_string(n));
        const uint8_t* h = dir.data() + at;
        const uint16_t flags = le16(h + 8), method = le16(h + 10);
        const uint16_t nameLength = le16(h + 28), extraLength = le16(h + 30), commentLength = le16(h + 32);
        if (at + 46 + nameLength + extraLength + commentLength > dir.size())
            return bad("directory entry " + std::to_string(n));
        FileEntry f;
        f.crc = le32(h + 16);
        f.csize = le32(h + 20);
        f.size = le32(h + 24);
        f.offset = le32(h + 42);
        f.path.assign(reinterpret_cast<const char*>(h + 46), nameLength);
        // a Zip64 extra field holds whichever of the three did not fit, in this order
        const uint8_t* extra = h + 46 + nameLength;
        for (size_t e = 0; e + 4 <= extraLength;) {
            const uint16_t id = le16(extra + e), size = le16(extra + e + 2);
            if (e + 4 + size > extraLength)
                break;
            if (id == 0x0001) {
                const uint8_t* q = extra + e + 4;
                size_t left = size;
                const auto take = [&](uint64_t& field) {
                    if (field == 0xFFFFFFFFu && left >= 8) {
                        field = le64(q);
                        q += 8;
                        left -= 8;
                    }
                };
                take(f.size);
                take(f.csize);
                take(f.offset);
            }
            e += 4 + size;
        }
        at += 46 + nameLength + extraLength + commentLength;
        if (f.path.ends_with('/'))
            continue;
        if (flags & 1)
            return bad("encrypted: " + f.path.substr(0, 200));
        if (method > 255)
            return bad("method");
        f.method = static_cast<uint8_t>(method);
        m.files.push_back(std::move(f));
    }
    if (m.files.empty())
        return bad("no files");
    if (auto checked = checkFiles(m.files, archiveSize, false); !checked)
        return std::unexpected(checked.error());
    return m;
}

uint64_t dataOffsetFromLocalHeader(std::span<const uint8_t> header, uint64_t offset, std::string_view expectedPath)
{
    if (header.size() < kLocalHeader || le32(header.data()) != 0x04034B50)
        return 0;
    const uint16_t nameLength = le16(header.data() + 26), extraLength = le16(header.data() + 28);
    if (header.size() < kLocalHeader + nameLength)
        return 0;
    const std::string_view name(reinterpret_cast<const char*>(header.data() + kLocalHeader), nameLength);
    if (name != expectedPath)
        return 0;
    return offset + kLocalHeader + nameLength + extraLength;
}

std::vector<std::string> parseLegacyList(std::string_view text)
{
    std::vector<std::string> out;
    if (text.starts_with("\xEF\xBB\xBF"))
        text.remove_prefix(3);
    while (!text.empty()) {
        const size_t newline = text.find('\n');
        std::string_view line = text.substr(0, newline);
        text = newline == std::string_view::npos ? std::string_view() : text.substr(newline + 1);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.remove_suffix(1);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
            line.remove_prefix(1);
        if (!line.empty() && unsafeReason(line).empty())
            out.emplace_back(line);
    }
    return out;
}

std::optional<InstallState> readInstallState(const fs::path& installDir)
{
    std::string text;
    if (!win::readFile(installDir / std::string(kStateFile), text, uint64_t(64) << 20))
        return std::nullopt;
    const auto doc = json::parse(text, nullptr, json::kManifestValues);
    if (!doc)
        return std::nullopt;
    auto manifest = parseManifest(*doc, true);
    if (!manifest)
        return std::nullopt;
    InstallState state;
    state.manifest = std::move(*manifest);
    state.installedAt = std::string(doc->str("installedAt").value_or(""));
    state.by = std::string(doc->str("by").value_or(""));
    state.channel = std::string(doc->str("channel").value_or(""));
    if (const json::Value* index = doc->find("index"); index && index->isArray()) {
        state.index.reserve(index->array.size());
        for (const auto& item : index->array) {
            IndexEntry e;
            e.path = std::string(item.str("path").value_or(""));
            if (e.path.empty() || !readU64(item, "size", e.size) || !readU64(item, "mtime", e.mtime))
                continue;
            state.index.push_back(std::move(e));
        }
    }
    return state;
}

std::string installStateJson(const InstallState& state)
{
    using json::Value;
    Value doc = manifestJson(state.manifest);
    doc.set("installedAt", Value::of(state.installedAt));
    doc.set("by", Value::of(state.by));
    doc.set("channel", Value::of(state.channel));
    Value& index = doc.set("index", Value::newArray());
    index.array.reserve(state.index.size());
    for (const auto& e : state.index) {
        Value& item = index.push(Value::newObject());
        item.set("path", Value::of(e.path));
        item.set("size", Value::of(e.size));
        item.set("mtime", Value::of(e.mtime));
    }
    std::string out = json::write(doc);
    out += '\n';
    return out;
}

json::Value planJson(const PlanData& plan)
{
    using json::Value;
    Value doc = Value::newObject();
    doc.set("schema", Value::of(kSchema));
    doc.set("install", Value::of(plan.installDir));
    doc.set("from", Value::of(plan.from));
    doc.set("archiveUrl", Value::of(plan.archiveUrl));
    doc.set("archiveSha256", Value::of(plan.archiveSha256));
    doc.set("manifest", manifestJson(plan.target));
    Value& fetch = doc.set("fetch", Value::newArray());
    for (const uint32_t i : plan.fetch)
        fetch.push(Value::of(uint64_t(i)));
    Value& keep = doc.set("keep", Value::newArray());
    for (const auto& e : plan.keep) {
        Value& item = keep.push(Value::newObject());
        item.set("path", Value::of(e.path));
        item.set("size", Value::of(e.size));
        item.set("mtime", Value::of(e.mtime));
    }
    Value& remove = doc.set("remove", Value::newArray());
    for (const auto& p : plan.remove)
        remove.push(Value::of(p));
    Value& spans = doc.set("spans", Value::newArray());
    for (const auto& s : plan.spans) {
        Value& pair = spans.push(Value::newArray());
        pair.push(Value::of(s.start));
        pair.push(Value::of(s.end));
    }
    return doc;
}

std::expected<PlanData, Error> parsePlan(const json::Value& doc)
{
    const auto bad = [](std::string detail) {
        return failure(codes::stagingBad, "The downloaded update is not complete. It will be downloaded again.", true, std::move(detail));
    };
    if (!doc.isObject() || doc.u64("schema") != uint64_t(kSchema))
        return bad("schema");
    PlanData plan;
    plan.installDir = std::string(doc.str("install").value_or(""));
    plan.from = std::string(doc.str("from").value_or(""));
    plan.archiveUrl = std::string(doc.str("archiveUrl").value_or(""));
    plan.archiveSha256 = std::string(doc.str("archiveSha256").value_or(""));
    const json::Value* manifest = doc.find("manifest");
    if (!manifest)
        return bad("manifest");
    auto target = parseManifest(*manifest, true);
    if (!target)
        return std::unexpected(target.error());
    plan.target = std::move(*target);
    const json::Value* fetch = doc.find("fetch");
    const json::Value* keep = doc.find("keep");
    const json::Value* remove = doc.find("remove");
    const json::Value* spans = doc.find("spans");
    if (!fetch || !fetch->isArray() || !keep || !keep->isArray() || !remove || !remove->isArray() || !spans || !spans->isArray())
        return bad("lists");
    for (const auto& v : fetch->array) {
        if (!v.integral || v.integer < 0 || static_cast<uint64_t>(v.integer) >= plan.target.files.size())
            return bad("fetch");
        plan.fetch.push_back(static_cast<uint32_t>(v.integer));
    }
    for (const auto& v : keep->array) {
        IndexEntry e;
        e.path = std::string(v.str("path").value_or(""));
        if (!unsafeReason(e.path).empty() || !readU64(v, "size", e.size) || !readU64(v, "mtime", e.mtime))
            return bad("keep");
        plan.keep.push_back(std::move(e));
    }
    for (const auto& v : remove->array) {
        if (!v.isString() || !unsafeReason(v.string).empty())
            return bad("remove");
        plan.remove.push_back(v.string);
    }
    uint64_t last = 0;
    for (const auto& v : spans->array) {
        if (!v.isArray() || v.array.size() != 2 || !v.array[0].integral || !v.array[1].integral)
            return bad("spans");
        Span s{ static_cast<uint64_t>(v.array[0].integer), static_cast<uint64_t>(v.array[1].integer) };
        if (v.array[0].integer < 0 || s.start < last || s.end <= s.start || s.end > plan.target.archiveSize)
            return bad("spans");
        last = s.end;
        plan.spans.push_back(s);
    }
    return plan;
}

std::vector<Span> coalesce(const Manifest& target, const std::vector<uint32_t>& fetch, bool& whole)
{
    // Another request costs a round trip; fetching across a gap costs its bytes. On a home line a round trip is
    // worth a few hundred kilobytes, so gaps up to this are fetched across.
    constexpr uint64_t kGap = uint64_t(256) << 10;
    std::vector<Span> spans;
    uint64_t total = 0;
    for (const uint32_t i : fetch) {
        const auto& f = target.files[i];
        if (f.csize == 0 && !target.legacy)
            continue;
        if (target.legacy || f.data == 0) {
            whole = true;
            break;
        }
        const Span s{ f.data, f.data + f.csize };
        if (!spans.empty() && s.start <= spans.back().end + kGap) {
            total += s.end - spans.back().end;
            spans.back().end = std::max(spans.back().end, s.end);
        } else {
            total += s.end - s.start;
            spans.push_back(s);
        }
    }
    // When most of the zip is wanted, the whole zip is one clean run of requests: no gaps to work out, and the
    // same run a server that refuses ranges answers.
    if (!whole && total * 10 >= target.archiveSize * 8)
        whole = true;
    if (whole && !fetch.empty())
        return { Span{ 0, target.archiveSize } };
    return spans;
}

}  // namespace portal::update::detail
