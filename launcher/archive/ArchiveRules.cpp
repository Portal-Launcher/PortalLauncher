// SPDX-License-Identifier: GPL-3.0-only
#include "ArchiveRules.h"

#include <QLocale>
#include <QObject>

#include <algorithm>
#include <limits>
#include <utility>

#include "SafeNames.h"

namespace ArchiveRules {

namespace {

constexpr qsizetype kMostEntries = 200'000;
constexpr qint64 kReserve = qint64(1024) * 1024 * 1024;
// More links than this behind each other is a circle.
constexpr int kMostHops = 40;

// Two paths with the same key are the same file on this system.
QString keyOf(const QString& path)
{
#ifdef Q_OS_MACOS
    QString key = path.normalized(QString::NormalizationForm_C);
#else
    QString key = path;
#endif
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    for (QChar& c : key)
        c = c.toCaseFolded();
#endif
    return key;
}

// "./a//b\c/" is "a/b/c". Some programs on Windows write their own slash into a zip.
QString cleaned(const QString& name)
{
    QString slashes = name;
    slashes.replace(QLatin1Char('\\'), QLatin1Char('/'));
    QStringList parts = slashes.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    parts.removeAll(QStringLiteral("."));
    return parts.join(QLatin1Char('/'));
}

// A name somebody else wrote, in a sentence of ours.
QString shown(const QString& name)
{
    const QString plain = SafeNames::plain(name.section(QLatin1Char('/'), -2, -1, QString::SectionSkipEmpty));
    return plain.size() > 80 ? plain.left(79) + QChar(0x2026) : plain;
}

QString sizeText(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes);
}

std::unexpected<QString> outside(const QString& name)
{
    return std::unexpected{ QObject::tr("Something in this archive (%1) would land outside its own folder, so nothing was unpacked. "
                                        "Get the archive from somewhere you trust.")
                                .arg(shown(name)) };
}

std::unexpected<QString> clash(const QString& name)
{
    return std::unexpected{ QObject::tr("Two files in this archive would become the same file here (%1), so nothing was unpacked. "
                                        "Whoever made it can rename one of them and pack it again.")
                                .arg(shown(name)) };
}

std::unexpected<QString> full(const QString& detail)
{
    return std::unexpected{ QObject::tr("There is not enough room on this disk, so nothing was changed. %1 Make some room and try again.").arg(detail) };
}

}  // namespace

QString damaged(const QString& name)
{
    return name.isEmpty() ? QObject::tr("This archive is damaged or incomplete. Get it again and try once more.")
                          : QObject::tr("This archive is damaged or incomplete (%1). Get it again and try once more.").arg(shown(name));
}

Limits limitsOf(Source source)
{
    switch (source) {
        case Source::OwnBackup:
            return {};
        case Source::Java:
        case Source::OwnUpdate:
            return { .links = true };
        case Source::Stranger:
            break;
    }
    return { .links = false, .entries = kMostEntries, .reserve = kReserve };
}

Listing::Listing(Source source, const QString& subfolder, Rename rename)
    : m_limits(limitsOf(source)), m_ownBackup(source == Source::OwnBackup), m_subfolder(cleaned(subfolder)), m_rename(std::move(rename))
{}

Result<> Listing::add(const Entry& entry)
{
    if (m_limits.entries > 0 && m_places.size() >= m_limits.entries)
        return std::unexpected{ QObject::tr("There are more than %1 files in this archive, more than Portal unpacks, so nothing was unpacked.")
                                    .arg(QLocale().toString(static_cast<qlonglong>(m_limits.entries))) };

    Place place;
    place.name = entry.name;
    place.kind = entry.kind;
    const QString last = entry.name.right(1);
    if (place.kind == Kind::File && (last == QLatin1String("/") || last == QLatin1String("\\")))
        place.kind = Kind::Folder;

    const QString name = cleaned(entry.name);
    if (!SafeNames::inArchive(name))
        return outside(entry.name);

    QString within = name;
    if (!m_subfolder.isEmpty()) {
        const QString start = m_subfolder + QLatin1Char('/');
        within = name.startsWith(start) ? name.mid(start.size()) : QString();
    }
    // The names are somebody else's: each part becomes one a file here can have.
    QString path = SafeNames::inArchive(within).value_or(QString());
    if (!path.isEmpty() && m_rename)
        path = m_rename(path);
    if (path.isEmpty()) {
        m_places.append(place);
        return {};
    }

    const bool link = place.kind == Kind::Link || place.kind == Kind::HardLink;
    if (place.kind == Kind::Other || (link && !m_limits.links)) {
        if (m_ownBackup) {
            m_leftOut.append(path);
            m_places.append(place);
            return {};
        }
        return std::unexpected{ link ? QObject::tr("There is a link to another place in this archive (%1), so nothing was unpacked. Whoever made "
                                                   "it can pack the files themselves instead.")
                                           .arg(shown(entry.name))
                                     : QObject::tr("There is something in this archive that is neither a file nor a folder (%1), so nothing was "
                                                   "unpacked.")
                                           .arg(shown(entry.name)) };
    }
    if (link) {
        place.target = entry.target;
        place.target.replace(QLatin1Char('\\'), QLatin1Char('/'));
        // A link starts where it lies; from the top of the disk it leads outside wherever it goes.
        if (place.target.isEmpty() || (place.kind == Kind::Link && place.target.startsWith(QLatin1Char('/'))))
            return outside(entry.name);
    }

    TRY(take(path, place.kind))
    place.path = path;
    if (place.kind == Kind::Link)
        m_links.insert(keyOf(path), place.target);
    if (place.kind == Kind::File) {
        if (entry.size > 0)
            m_size = entry.size > std::numeric_limits<qint64>::max() - m_size ? std::numeric_limits<qint64>::max() : m_size + entry.size;
        m_byName.insert(name, m_places.size());
    } else if (place.kind == Kind::HardLink) {
        m_byName.insert(name, m_places.size());
        m_hardTargets.insert(m_places.size(), place.target);
    }
    m_places.append(place);
    return {};
}

// Every name is taken once, with the folders above it. So a file never lands on another one, and never goes through a link.
Result<> Listing::take(const QString& path, Kind kind)
{
    for (qsizetype slash = path.indexOf(QLatin1Char('/')); slash >= 0; slash = path.indexOf(QLatin1Char('/'), slash + 1)) {
        const QString above = keyOf(path.left(slash));
        const auto there = m_taken.constFind(above);
        if (there == m_taken.constEnd())
            m_taken.insert(above, Kind::Folder);
        else if (there.value() != Kind::Folder)
            return clash(path);
    }
    const QString key = keyOf(path);
    const auto there = m_taken.constFind(key);
    if (there == m_taken.constEnd())
        m_taken.insert(key, kind);
    else if (kind != Kind::Folder || there.value() != Kind::Folder)
        return clash(path);
    return {};
}

// Walks the way the system would, through the other links in the archive as well: reading ".." as text would believe a
// link that leads through another link.
bool Listing::staysInside(const QString& path, const QString& target) const
{
    QStringList at = path.split(QLatin1Char('/'));
    at.removeLast();
    QStringList ahead = target.split(QLatin1Char('/'));
    int hops = 0;
    while (!ahead.isEmpty()) {
        const QString part = ahead.takeFirst();
        if (part.isEmpty() || part == QLatin1String("."))
            continue;
        if (part == QLatin1String("..")) {
            if (at.isEmpty())
                return false;
            at.removeLast();
            continue;
        }
        if (!SafeNames::isPlain(part))
            return false;
        at.append(part);
        const auto link = m_links.constFind(keyOf(at.join(QLatin1Char('/'))));
        if (link == m_links.constEnd())
            continue;
        if (++hops > kMostHops)
            return false;
        at.removeLast();
        ahead = link.value().split(QLatin1Char('/')) + ahead;
    }
    return true;
}

Result<> Listing::finish()
{
    for (Place& place : m_places) {
        if (place.path.isEmpty())
            continue;
        if (place.kind == Kind::Link && !staysInside(place.path, place.target))
            return outside(place.name);
        if (place.kind != Kind::HardLink)
            continue;
        // Followed to the file itself, which has to be one of those that are unpacked.
        QString target = cleaned(place.target);
        const Place* file = nullptr;
        for (int hops = 0; hops < kMostHops; hops++) {
            const auto at = m_byName.constFind(target);
            if (at == m_byName.constEnd())
                break;
            const Place& other = std::as_const(m_places).at(at.value());
            if (other.kind == Kind::File) {
                file = &other;
                break;
            }
            // the name in the archive: `other.target` may be a path here by now
            target = cleaned(m_hardTargets.value(at.value()));
        }
        if (!file)
            return outside(place.name);
        place.target = file->path;
    }
    return {};
}

Room::Room(Source source, qint64 free) : m_reserve(limitsOf(source).reserve), m_free(free), m_allowed(-1)
{
    if (m_reserve > 0 && free >= 0)
        m_allowed = std::max(free - m_reserve, std::min(free, kSmall));
}

Result<> Room::fits(qint64 stated) const
{
    if (m_free < 0)
        return {};
    if (stated > (m_allowed >= 0 ? m_allowed : m_free))
        return full(m_reserve > 0 ? QObject::tr("Unpacking takes %1, %2 is free, and Portal leaves %3 of it alone.")
                                        .arg(sizeText(stated), sizeText(m_free), sizeText(m_reserve))
                                  : QObject::tr("Unpacking takes %1, and %2 is free.").arg(sizeText(stated), sizeText(m_free)));
    return {};
}

Result<> Room::take(qint64 bytes)
{
    if (bytes > std::numeric_limits<qint64>::max() - m_taken || (m_allowed >= 0 && m_taken + bytes > m_allowed))
        return full(QObject::tr("What came out of the archive took more than there is to spare."));
    m_taken += bytes;
    return {};
}

Result<> Room::measured(qint64 freeNow) const
{
    if (m_reserve > 0 && freeNow >= 0 && freeNow < m_reserve && m_taken > kSmall)
        return full(QObject::tr("The disk filled up while the archive was unpacked."));
    return {};
}

}  // namespace ArchiveRules
