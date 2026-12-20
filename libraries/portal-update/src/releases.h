// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "http.h"
#include "portal/update.h"

#include <expected>
#include <optional>
#include <stop_token>
#include <string_view>
#include <vector>

namespace portal::update::detail {

/// GitHub's release list (or the website's copy of it): drafts dropped, pre-releases only when asked, and only
/// releases that can be installed and checked. Newest first. Empty optional when it is not such a list.
/// With `downloads` (Options::downloadsUrl), each file's address is made from it, the tag and the file's fixed
/// name, and the addresses the list gives are not used: a list can only say which releases there are.
std::optional<std::vector<Release>> parseReleaseList(std::string_view text, bool prereleases, std::string_view downloads);

/// -1, 0 or 1 as version `a` is older than, the same as or newer than `b`.
int compareVersions(std::string_view a, std::string_view b);

/// <downloads><version>/<name>.
std::string releaseFileUrl(std::string_view downloads, std::string_view version, std::string_view name);

/// A file name that goes into an address as it is: letters, digits and . _ + - only, and no more than 255.
bool plainFileName(std::string_view name);

/// Whether each file of the release is exactly where releaseFileUrl() puts it, under its own version: so a release
/// cannot be given another one's files under its name.
bool downloadable(const Release& r, std::string_view downloads);

/// portal-latest.txt: the newest version and its manifest's sha256 (lines 1, 4 and 5).
std::optional<Release> parseLatestFile(std::string_view text, std::string_view latestUrl);

std::expected<std::vector<Release>, Error> fetchReleases(Http& http, const Options& options, bool prereleases, std::stop_token stop);

}  // namespace portal::update::detail
