// SPDX-License-Identifier: GPL-3.0-only
#include "TrialLog.h"

#include <QRegularExpression>

#include <algorithm>
#include <array>

namespace WorldTest {

namespace {

constexpr qsizetype TAIL = 6000;

template <size_t N>
bool any(const QString& line, const std::array<QLatin1String, N>& of)
{
    return std::any_of(of.cbegin(), of.cend(), [&line](QLatin1String part) { return line.contains(part, Qt::CaseInsensitive); });
}

const std::array LAND{ QLatin1String("Couldn't load chunk"),  QLatin1String("Failed to load chunk"),      QLatin1String("Failed to parse chunk"),
                       QLatin1String("errors when loading section"), QLatin1String("Failed to read chunk"), QLatin1String("Chunk file at") };
const std::array UNKNOWN{ QLatin1String("Unknown registry"), QLatin1String("Skipping BlockEntity"), QLatin1String("Skipping block entity"),
                          QLatin1String("Skipping Entity"),  QLatin1String("invalid item"),         QLatin1String("Unknown item"),
                          QLatin1String("Unknown block"),    QLatin1String("missing registry"),     QLatin1String("Failed to load data for block entity") };

}  // namespace

void TrialLog::add(const QString& line)
{
    if (line.isEmpty())
        return;
    m_tail.append(line);
    if (m_tail.size() > TAIL + 1000)
        m_tail.remove(0, m_tail.size() - TAIL);

    // Chat is in the log too, and a mod or a sign may say anything: these come from the server's own thread.
    if (!m_entered && line.contains(QLatin1String(" logged in with entity id ")) && !line.contains(QLatin1String("[CHAT]")))
        m_entered = m_opening = m_up = true;
    if (!m_opening && (line.contains(QLatin1String("Starting integrated minecraft server")) || line.contains(QLatin1String("Preparing start region"))))
        m_opening = m_up = true;
    if (!m_up && (line.contains(QLatin1String("Sound engine started")) || line.contains(QLatin1String("Created: 1024x512x")) || line.contains(QLatin1String("-atlas"))))
        m_up = true;

    if (line.contains(QLatin1String("All dimensions are saved")) || line.contains(QLatin1String("All chunks are saved")))
        m_saved = true;

    if (any(line, LAND)) {
        m_badLand++;
        return;
    }
    if (!any(line, UNKNOWN))
        return;
    static const QRegularExpression name(QStringLiteral("(?<![\\w:./-])([a-z][a-z0-9_.-]*):([a-z0-9_][a-z0-9_./-]*)"));
    auto found = name.globalMatch(line);
    while (found.hasNext()) {
        const auto match = found.next();
        const QString space = match.captured(1);
        if (space == QLatin1String("minecraft") || space == QLatin1String("java") || space == QLatin1String("https"))
            continue;
        m_unknown[match.captured(0).toUtf8()]++;
        break;
    }
}

}  // namespace WorldTest
