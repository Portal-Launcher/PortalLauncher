// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/McVersion.h"

#include <QRegularExpression>

namespace Runtime {

McVersion McVersion::parse(const QString& text)
{
    static const QRegularExpression s_regex(QStringLiteral("^(\\d+)\\.(\\d+)(?:\\.(\\d+))?(?:[-_ ](.+))?$"));
    McVersion version;
    version.m_text = text.trimmed();
    const QRegularExpressionMatch match = s_regex.match(version.m_text);
    if (!match.hasMatch())
        return version;

    bool ok = true;
    for (int i = 0; i < 3; ++i) {
        const QString part = match.captured(i + 1);
        if (part.isEmpty())
            continue;
        bool partOk = false;
        const int value = part.toInt(&partOk);
        ok = ok && partOk;
        version.m_parts[i] = value;
    }
    if (!ok)
        return version;

    // "pre1", "rc2", "snapshot-3": anything after the numbers means it is not the release itself
    version.m_preRelease = !match.captured(4).isEmpty();
    version.m_valid = true;
    return version;
}

bool McVersion::atLeast(int wantMajor, int wantMinor, int wantPatch) const
{
    if (!m_valid)
        return false;
    if (m_parts[0] != wantMajor)
        return m_parts[0] > wantMajor;
    if (m_parts[1] != wantMinor)
        return m_parts[1] > wantMinor;
    return m_parts[2] >= wantPatch;
}

int McVersion::compare(const McVersion& other) const
{
    if (m_valid != other.m_valid)
        return m_valid ? 1 : -1;
    for (int i = 0; i < 3; ++i) {
        if (m_parts[i] != other.m_parts[i])
            return m_parts[i] < other.m_parts[i] ? -1 : 1;
    }
    if (m_preRelease != other.m_preRelease)
        return m_preRelease ? -1 : 1;
    return 0;
}

int requiredJavaMajor(const McVersion& version)
{
    if (!version.isValid())
        return 0;
    if (version.isYearly())
        return 25;
    if (version.atLeast(1, 20, 5))
        return 21;
    if (version.atLeast(1, 18))
        return 17;
    if (version.atLeast(1, 17))
        return 16;
    return 8;
}

bool looksLikeWeeklySnapshot(const QString& text)
{
    static const QRegularExpression s_regex(QStringLiteral("^\\d{2}w\\d{2}[a-z]$"));
    return s_regex.match(text.trimmed()).hasMatch();
}

}  // namespace Runtime
