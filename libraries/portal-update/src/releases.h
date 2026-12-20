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
std::optional<std::vector<Release>> parseReleaseList(std::string_view text, bool prereleases);

/// portal-latest.txt: the newest version and its manifest's sha256 (lines 1, 4 and 5).
std::optional<Release> parseLatestFile(std::string_view text, std::string_view latestUrl);

std::expected<std::vector<Release>, Error> fetchReleases(Http& http, const Options& options, bool prereleases, std::stop_token stop);

}  // namespace portal::update::detail
