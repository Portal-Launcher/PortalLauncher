// SPDX-License-Identifier: GPL-3.0-only
// The list of published versions: GitHub's API first, the website's copy of it when GitHub fails or limits the
// rate, and the newest release's portal-latest.txt when both are out of reach.
#include "releases.h"

#include "internal.h"

#include <algorithm>
#include <cctype>
#include <charconv>

namespace portal::update::detail {

namespace {

constexpr size_t kListLimit = size_t(16) << 20;

std::string lower(std::string_view s)
{
    std::string out(s);
    for (char& c : out)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

/// The sha256 CI wrote into the release body for one file: "sha256 <name> <hex>" on a line of its own.
std::string bodySum(std::string_view body, std::string_view name)
{
    const std::string want = lower(name);
    size_t at = 0;
    while (at < body.size()) {
        const size_t newline = body.find('\n', at);
        std::string_view line = body.substr(at, newline == std::string_view::npos ? std::string_view::npos : newline - at);
        at = newline == std::string_view::npos ? body.size() : newline + 1;
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
            line.remove_prefix(1);
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r'))
            line.remove_suffix(1);
        if (!line.starts_with("sha256 "))
            continue;
        line.remove_prefix(7);
        const size_t space = line.find(' ');
        if (space == std::string_view::npos)
            continue;
        std::string_view hex = line.substr(space + 1);
        while (!hex.empty() && hex.front() == ' ')
            hex.remove_prefix(1);
        Digest d{};
        if (lower(line.substr(0, space)) == want && fromHex(hex, d))
            return toHex(d);
    }
    return {};
}

/// GitHub's own sha256 of an asset, "sha256:<hex>".
std::string digestOf(const json::Value& asset)
{
    const auto digest = asset.str("digest");
    Digest d{};
    if (digest && digest->starts_with("sha256:") && fromHex(digest->substr(7), d))
        return toHex(d);
    return {};
}

/// The two places a sha256 is published must agree; one is enough. Empty when they disagree or neither has it.
bool agree(const std::string& fromBody, const std::string& fromDigest, std::string& out)
{
    if (!fromBody.empty() && !fromDigest.empty() && fromBody != fromDigest)
        return false;
    out = fromBody.empty() ? fromDigest : fromBody;
    return true;
}

/// The release notes without the part CI generates below its marker.
std::string notesOf(std::string body)
{
    std::string text;
    text.reserve(body.size());
    for (const char c : body) {
        if (c != '\r')
            text += c;
    }
    const size_t marker = text.find("Release notes go above this comment");
    if (marker != std::string::npos) {
        const size_t open = text.rfind("<!--", marker);
        text.resize(open == std::string::npos ? marker : open);
    }
    while (!text.empty() && (text.back() == '\n' || text.back() == ' '))
        text.pop_back();
    size_t start = 0;
    while (start < text.size() && (text[start] == '\n' || text[start] == ' '))
        ++start;
    return text.substr(start);
}

}  // namespace

int compareVersions(std::string_view a, std::string_view b)
{
    // "2.10.0" after "2.9.1": each dotted part as a number; a pre-release ("2.2.0-rc1") before its release
    const auto split = [](std::string_view v) {
        const size_t cut = v.find_first_of("-+");
        return std::pair{ v.substr(0, cut), cut == std::string_view::npos ? std::string_view() : v.substr(cut) };
    };
    auto [coreA, tagA] = split(a);
    auto [coreB, tagB] = split(b);
    while (!coreA.empty() || !coreB.empty()) {
        const auto part = [](std::string_view& core) {
            const size_t dot = core.find('.');
            const std::string_view p = core.substr(0, dot);
            core = dot == std::string_view::npos ? std::string_view() : core.substr(dot + 1);
            return p;
        };
        const std::string_view pa = part(coreA), pb = part(coreB);
        uint64_t na = 0, nb = 0;
        const bool numA = !pa.empty() && std::from_chars(pa.data(), pa.data() + pa.size(), na).ptr == pa.data() + pa.size();
        const bool numB = !pb.empty() && std::from_chars(pb.data(), pb.data() + pb.size(), nb).ptr == pb.data() + pb.size();
        if (numA && numB) {
            if (na != nb)
                return na < nb ? -1 : 1;
        } else if (const int c = pa.compare(pb); c != 0) {
            return c < 0 ? -1 : 1;
        }
    }
    if (tagA.empty() != tagB.empty())
        return tagA.empty() ? 1 : -1;
    // pre-releases as semver orders them: part by part, numbers by value and before words ("beta.10" after "beta.9")
    tagA.remove_prefix(std::min<size_t>(1, tagA.size()));
    tagB.remove_prefix(std::min<size_t>(1, tagB.size()));
    while (!tagA.empty() || !tagB.empty()) {
        if (tagA.empty() || tagB.empty())
            return tagA.empty() ? -1 : 1;  // fewer parts, all equal: the older
        const auto part = [](std::string_view& tag) {
            const size_t dot = tag.find('.');
            const std::string_view p = tag.substr(0, dot);
            tag = dot == std::string_view::npos ? std::string_view() : tag.substr(dot + 1);
            return p;
        };
        const std::string_view pa = part(tagA), pb = part(tagB);
        uint64_t na = 0, nb = 0;
        const bool numA = !pa.empty() && std::from_chars(pa.data(), pa.data() + pa.size(), na).ptr == pa.data() + pa.size();
        const bool numB = !pb.empty() && std::from_chars(pb.data(), pb.data() + pb.size(), nb).ptr == pb.data() + pb.size();
        if (numA != numB)
            return numA ? -1 : 1;
        if (numA ? na != nb : pa != pb)
            return (numA ? na < nb : pa < pb) ? -1 : 1;
    }
    return 0;
}

std::optional<std::vector<Release>> parseReleaseList(std::string_view text, bool prereleases, std::string_view downloads)
{
    const auto doc = json::parse(text);
    if (!doc || !doc->isArray())
        return std::nullopt;
    std::vector<Release> out;
    for (const auto& item : doc->array) {
        if (!item.isObject() || item.flag("draft").value_or(true))
            continue;
        Release r;
        r.prerelease = item.flag("prerelease").value_or(false);
        if (r.prerelease && !prereleases)
            continue;
        r.version = std::string(item.str("tag_name").value_or(""));
        if (!releaseVersion(r.version))
            continue;  // the web installer's own release ("installer"), and any other tag that is no version
        r.published = std::string(item.str("published_at").value_or(""));
        r.page = std::string(item.str("html_url").value_or(""));
        const std::string body(item.str("body").value_or(""));
        r.notes = notesOf(body);
        const std::string zipName = "PortalLauncher-Windows-MSVC-" + r.version + ".zip";
        const json::Value* assets = item.find("assets");
        if (!assets || !assets->isArray())
            continue;
        const json::Value* manifest = nullptr;
        const json::Value* zip = nullptr;
        for (const auto& asset : assets->array) {
            const auto name = asset.str("name");
            if (!name || !asset.str("browser_download_url"))
                continue;
            if (*name == kManifestAsset)
                manifest = &asset;
            else if (*name == zipName)
                zip = &asset;
        }
        const auto address = [&](const json::Value& asset, std::string_view name) {
            return downloads.empty() ? std::string(*asset.str("browser_download_url")) : releaseFileUrl(downloads, r.version, name);
        };
        if (zip) {
            r.archiveUrl = address(*zip, zipName);
            r.archiveSize = zip->u64("size").value_or(0);
            if (!agree(bodySum(body, zipName), digestOf(*zip), r.archiveSha256))
                continue;  // the two published sums disagree: nothing about this release can be trusted
        }
        if (manifest) {
            std::string sum;
            if (!agree(bodySum(body, kManifestAsset), digestOf(*manifest), sum))
                continue;
            if (!sum.empty()) {
                r.manifestUrl = address(*manifest, kManifestAsset);
                r.manifestSha256 = sum;
            }
        }
        // installable either from its manifest, or from its whole zip checked by the zip's sum, when it is one of the
        // releases from before signatures this engine knows
        if (r.manifestUrl.empty() && (r.archiveUrl.empty() || r.archiveSha256.empty() || r.archiveSize == 0 ||
                                      !knownUnsignedRelease(r.version, r.archiveSize, r.archiveSha256)))
            continue;
        out.push_back(std::move(r));
    }
    // newest version first, by the versions themselves: a date in a list is only a tie-break
    std::stable_sort(out.begin(), out.end(), [](const Release& a, const Release& b) {
        const int c = compareVersions(a.version, b.version);
        return c != 0 ? c > 0 : a.published > b.published;
    });
    return out;
}

std::string releaseFileUrl(std::string_view downloads, std::string_view version, std::string_view name)
{
    std::string url(downloads);
    url += version;
    url += '/';
    url += name;
    return url;
}

bool plainFileName(std::string_view name)
{
    if (name.empty() || name.size() > 255 || name.front() == '.')
        return false;
    return std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '_' || c == '+' || c == '-';
    });
}

bool downloadable(const Release& r, std::string_view downloads)
{
    if (downloads.empty())
        return true;
    if (!validVersion(r.version) || r.version.find("..") != std::string::npos)
        return false;
    return (r.manifestUrl.empty() || r.manifestUrl == releaseFileUrl(downloads, r.version, kManifestAsset)) &&
           (r.archiveUrl.empty() ||
            r.archiveUrl == releaseFileUrl(downloads, r.version, "PortalLauncher-Windows-MSVC-" + r.version + ".zip"));
}

std::optional<Release> parseLatestFile(std::string_view text, std::string_view latestUrl)
{
    std::vector<std::string_view> lines;
    while (!text.empty() && lines.size() < 8) {
        const size_t newline = text.find('\n');
        std::string_view line = text.substr(0, newline);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.remove_suffix(1);
        lines.push_back(line);
        text = newline == std::string_view::npos ? std::string_view() : text.substr(newline + 1);
    }
    Digest d{};
    if (lines.size() < 5 || !releaseVersion(lines[0]) || lines[3] != kManifestAsset || !fromHex(lines[4], d))
        return std::nullopt;
    Release r;
    r.version = std::string(lines[0]);
    r.manifestSha256 = toHex(d);
    // .../releases/latest/download/portal-latest.txt names the newest; its files are under .../releases/download/<v>/
    const std::string_view latest = "/latest/download/";
    const size_t at = latestUrl.find(latest);
    std::string base;
    if (at != std::string_view::npos)
        base = std::string(latestUrl.substr(0, at)) + "/download/" + r.version + "/";
    else
        base = std::string(latestUrl.substr(0, latestUrl.rfind('/') + 1));
    r.manifestUrl = base + std::string(kManifestAsset);
    return r;
}

std::expected<std::vector<Release>, Error> fetchReleases(Http& http, const Options& options, bool prereleases, std::stop_token stop)
{
    std::string why;
    const auto note = [&why](std::string_view source, std::string_view what) {
        if (!why.empty())
            why += "; ";
        why += std::string(source) + ": " + std::string(what);
    };
    const auto attempt = [&](const std::string& url, std::string_view source) -> std::optional<std::vector<Release>> {
        if (url.empty())
            return std::nullopt;
        auto reply = http.get(url, kListLimit, stop, true);
        if (!reply) {
            note(source, reply.error().code);
            return std::nullopt;
        }
        if (reply->status != 200) {
            note(source, reply->rateLimited ? "rate limited" : "status " + std::to_string(reply->status));
            return std::nullopt;
        }
        auto list = parseReleaseList(reply->body, prereleases, options.downloadsUrl);
        if (!list || list->empty()) {
            // Portal has releases: an answer with none it can read is an answer whose shape changed
            note(source, list ? "no releases" : "unreadable");
            return std::nullopt;
        }
        return list;
    };
    // the one path that must never break: GitHub's own latest release, by its fixed file
    const auto latest = [&]() -> std::optional<Release> {
        if (options.latestUrl.empty())
            return std::nullopt;
        auto reply = http.get(options.latestUrl, 4096, stop);
        if (reply && reply->status == 200) {
            if (auto parsed = parseLatestFile(reply->body, options.latestUrl))
                return parsed;
            note("latest", "unreadable");
        } else {
            note("latest", reply ? "status " + std::to_string(reply->status) : reply.error().code);
        }
        return std::nullopt;
    };
    if (auto list = attempt(options.releasesUrl, "github"))
        return std::move(*list);
    if (stop.stop_requested())
        return failure(codes::cancelled, "Stopped.");
    if (auto list = attempt(options.mirrorUrl, "website")) {
        // The website's copy is rebuilt when the site is, so it can be behind GitHub: what GitHub calls its latest
        // release goes first when the copy does not have it yet.
        if (auto newest = latest(); newest && compareVersions(newest->version, list->front().version) > 0)
            list->insert(list->begin(), std::move(*newest));
        return std::move(*list);
    }
    if (stop.stop_requested())
        return failure(codes::cancelled, "Stopped.");
    if (auto newest = latest())
        return std::vector<Release>{ std::move(*newest) };
    if (stop.stop_requested())
        return failure(codes::cancelled, "Stopped.");
    return failure(codes::releasesUnavailable, "Portal could not get the list of versions. Check the connection and try again.", true, why);
}

}  // namespace portal::update::detail
