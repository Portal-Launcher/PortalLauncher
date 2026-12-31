// SPDX-License-Identifier: GPL-3.0-only
#include "WhatsNew.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>

namespace SelfUpdate {

namespace {

constexpr int kVersion = 1;
constexpr int kKept = 12;
// Notes are a page or two. Something far longer is not kept.
constexpr qsizetype kLongest = 64 * 1024;

bool same(const QString& a, const QString& b)
{
    return !newer(a, b) && !newer(b, a);
}

QString plain(QString text)
{
    static const QRegularExpression link(QStringLiteral("!?\\[([^\\]]*)\\]\\([^)]*\\)"));
    static const QRegularExpression marks(QStringLiteral("\\*{1,2}|`"));
    text.replace(link, QStringLiteral("\\1"));
    text.remove(marks);
    return text.simplified();
}

NoteLine lineOf(QString text)
{
    NoteLine line;
    static const QRegularExpression go(QStringLiteral("<!--\\s*go:([a-z]+(?:/[a-z-]+)?)\\s*-->"));
    static const QRegularExpression comment(QStringLiteral("<!--.*?-->"));
    if (const auto match = go.match(text); match.hasMatch())
        line.go = match.captured(1);
    text.remove(comment);
    text = text.trimmed();
    static const QRegularExpression lead(QStringLiteral("^\\*\\*(.+?)\\*\\*\\s*(.*)$"));
    if (const auto match = lead.match(text); match.hasMatch()) {
        line.lead = plain(match.captured(1));
        line.text = plain(match.captured(2));
    } else {
        line.text = plain(text);
    }
    return line;
}

}  // namespace

Notes readNotes(const QString& markdown)
{
    Notes out;
    QString text = markdown;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    // Below the first comment that takes more than one line, or the heading over the files, everything is the build's.
    static const QRegularExpression below(QStringLiteral("(?m)^<!--(?![^\\n]*-->)|^## Download and install\\s*$"));
    if (const auto match = below.match(text); match.hasMatch())
        text.truncate(match.capturedStart());

    static const QRegularExpression bullet(QStringLiteral("^\\s*[-*+]\\s+(.*)$"));
    static const QRegularExpression heading(QStringLiteral("^#{1,6}\\s+(.*?)\\s*#*$"));
    QString open;
    bool inBullet = false;
    const auto close = [&] {
        if (open.trimmed().isEmpty()) {
            open.clear();
            return;
        }
        NoteLine line = lineOf(open);
        line.item = inBullet;
        open.clear();
        if (line.lead.isEmpty() && line.text.isEmpty())
            return;
        if (out.sections.isEmpty() && !inBullet) {
            const QString whole = QString(line.lead + QLatin1Char(' ') + line.text).trimmed();
            out.intro += out.intro.isEmpty() ? whole : QStringLiteral("\n\n") + whole;
            return;
        }
        if (out.sections.isEmpty())
            out.sections.append(NoteSection{});
        out.sections.last().lines.append(line);
    };
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& line : lines) {
        if (const auto match = heading.match(line); match.hasMatch()) {
            close();
            inBullet = false;
            out.sections.append({ plain(match.captured(1)), {} });
        } else if (const auto item = bullet.match(line); item.hasMatch()) {
            close();
            inBullet = true;
            open = item.captured(1);
        } else if (line.trimmed().isEmpty()) {
            close();
            inBullet = false;
        } else {
            open += (open.isEmpty() ? QString() : QStringLiteral(" ")) + line.trimmed();
        }
    }
    close();
    out.sections.removeIf([](const NoteSection& section) { return section.lines.isEmpty(); });
    return out;
}

WhatsNew::WhatsNew(QString file) : m_file(std::move(file))
{
    QFile in(m_file);
    if (m_file.isEmpty() || !in.open(QIODevice::ReadOnly))
        return;
    const QJsonObject all = QJsonDocument::fromJson(in.readAll()).object();
    // Written by a newer Portal: read, and left as it is.
    m_writable = all.value(QLatin1String("v")).toInt(kVersion) <= kVersion;
    m_from = all.value(QLatin1String("from")).toString();
    m_to = all.value(QLatin1String("to")).toString();
    m_ran = all.value(QLatin1String("ran")).toString();
    m_said = all.value(QLatin1String("said")).toBool(true);
    const QJsonArray kept = all.value(QLatin1String("notes")).toArray();
    for (const QJsonValue& value : kept) {
        const QJsonObject one = value.toObject();
        const KeptNotes notes{ one.value(QLatin1String("version")).toString(), one.value(QLatin1String("published")).toString(),
                               one.value(QLatin1String("notes")).toString() };
        if (!notes.version.isEmpty())
            m_kept.append(notes);
    }
}

void WhatsNew::write() const
{
    if (m_file.isEmpty() || !m_writable)
        return;
    QJsonArray kept;
    for (const KeptNotes& one : m_kept)
        kept.append(QJsonObject{ { "version", one.version }, { "published", one.published }, { "notes", one.notes } });
    QSaveFile out(m_file);
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(QJsonObject{ { "v", kVersion }, { "from", m_from }, { "to", m_to }, { "ran", m_ran }, { "said", m_said }, { "notes", kept } }).toJson(QJsonDocument::Compact));
    out.commit();
}

void WhatsNew::learn(const QList<Release>& releases, bool beta)
{
    bool changed = false;
    for (const Release& release : releases) {
        if (!release.valid() || release.notes.trimmed().isEmpty() || release.notes.size() > kLongest || (release.prerelease && !beta))
            continue;
        const auto there = std::find_if(m_kept.begin(), m_kept.end(), [&release](const KeptNotes& one) { return same(one.version, release.version); });
        if (there == m_kept.end()) {
            m_kept.append({ release.version, release.published, release.notes });
            changed = true;
        } else if (there->notes != release.notes) {
            // Notes get corrected after a release.
            there->notes = release.notes;
            changed = true;
        }
    }
    if (!changed)
        return;
    std::stable_sort(m_kept.begin(), m_kept.end(), [](const KeptNotes& a, const KeptNotes& b) { return newer(a.version, b.version); });
    if (m_kept.size() > kKept)
        m_kept.resize(kKept);
    write();
}

void WhatsNew::went(const QString& from, const QString& to)
{
    if (!newer(to, from))
        return;
    m_from = from;
    m_to = to;
    m_said = false;
    write();
}

void WhatsNew::ran(const QString& running, bool tell)
{
    const QString before = m_ran;
    if (before == running)
        return;
    m_ran = running;
    if (tell && !before.isEmpty() && newer(running, before))
        went(before, running);
    else
        write();
}

QList<KeptNotes> WhatsNew::between(const QString& running, const QString& next) const
{
    QList<KeptNotes> out;
    for (const KeptNotes& one : m_kept) {
        if (!newer(one.version, next) && newer(one.version, running))
            out.append(one);
    }
    if (out.isEmpty() || !same(out.first().version, next))
        return {};
    return out;
}

QList<KeptNotes> WhatsNew::since(const QString& running) const
{
    return m_from.isEmpty() || !same(m_to, running) ? QList<KeptNotes>() : between(m_from, running);
}

QList<KeptNotes> WhatsNew::upTo(const QString& running) const
{
    QList<KeptNotes> out;
    for (const KeptNotes& one : m_kept) {
        if (!newer(one.version, running))
            out.append(one);
    }
    return out;
}

bool WhatsNew::waiting(const QString& running) const
{
    return !m_said && !since(running).isEmpty();
}

void WhatsNew::said()
{
    if (m_said)
        return;
    m_said = true;
    write();
}

}  // namespace SelfUpdate
