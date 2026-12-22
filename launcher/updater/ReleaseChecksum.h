// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QRegularExpression>
#include <QString>

/** Release descriptions carry the sha256 of every download twice, written by
 *  .github/scripts/write-release-body.py: as HTML comment lines, which every
 *  Portal since 1.0.8 reads,
 *
 *      <!--
 *      sha256 PortalLauncher-Windows-MSVC-1.0.8.zip 3f2a...
 *      -->
 *
 *  and as a list people can see, which Portal reads too from the release after 2.2.0 on:
 *
 *      - `PortalLauncher-Windows-MSVC-2.3.0.zip`: `3f2a...`
 *
 *  This is how the updater verifies a download without a ".sha256" file
 *  cluttering the release page. Either form counts only on a line of its own,
 *  with a full 64-digit hash. When both name the asset they must agree: a
 *  release whose two lists say different things says nothing. Returns the
 *  lowercase hex digest, or an empty string when the body has no entry for that
 *  asset (or two that disagree). Header-only so the updater executable and the
 *  tests share it. */
inline QString releaseBodyChecksum(const QString& body, const QString& assetName)
{
    static const QRegularExpression hidden(QStringLiteral("(?m)^\\s*sha256\\s+(\\S+)\\s+([0-9A-Fa-f]{64})\\s*$"));
    static const QRegularExpression visible(QStringLiteral("(?m)^\\s*[-*]\\s+`([^`\\s]+)`:\\s+`([0-9A-Fa-f]{64})`\\s*$"));
    QString found;
    for (const auto* form : { &hidden, &visible }) {
        auto it = form->globalMatch(body);
        while (it.hasNext()) {
            const auto match = it.next();
            if (match.captured(1).compare(assetName, Qt::CaseInsensitive) != 0)
                continue;
            const QString digest = match.captured(2).toLower();
            if (!found.isEmpty() && found != digest)
                return {};
            found = digest;
        }
    }
    return found;
}
