// SPDX-License-Identifier: GPL-3.0-only
#include "SkinHistory.h"

#include "SkinFiles.h"
#include "SkinImports.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUrl>

#include <algorithm>

namespace Wardrobe {

bool HistoryEntry::hasSource(const QString& kind, const QString& detail) const
{
    return std::any_of(sources.begin(), sources.end(), [&](const HistorySource& s) { return s.kind == kind && (detail.isEmpty() || s.detail == detail); });
}

QString textureHashOf(const QString& url)
{
    const QUrl parsed(url);
    if (!parsed.host().endsWith(QLatin1String("textures.minecraft.net")))
        return {};
    const QString last = parsed.path().section(QLatin1Char('/'), -1);
    for (const QChar c : last) {
        if (!c.isLetterOrNumber())
            return {};
    }
    return last.toLower();
}

QString historyFolderName(const QString& profileId)
{
    QString out;
    for (const QChar c : profileId.toLower()) {
        if ((c >= QLatin1Char('0') && c <= QLatin1Char('9')) || (c >= QLatin1Char('a') && c <= QLatin1Char('f')))
            out.append(c);
    }
    return out.left(64);
}

SkinHistory::SkinHistory(const QString& folder) : m_folder(folder) {}

QString SkinHistory::filePath() const
{
    return QDir(m_folder).filePath(QStringLiteral("history.json"));
}

QString SkinHistory::picturePath(const QString& key) const
{
    return QDir(m_folder).filePath(QStringLiteral("textures/") + key + QStringLiteral(".png"));
}

int SkinHistory::indexOf(const QString& key) const
{
    for (int i = 0; i < m_entries.size(); i++) {
        if (m_entries.at(i).key == key)
            return i;
    }
    return -1;
}

const HistoryEntry* SkinHistory::find(const QString& key) const
{
    const int at = indexOf(key);
    return at < 0 ? nullptr : &m_entries.at(at);
}

bool SkinHistory::load()
{
    m_entries.clear();
    m_wearing.clear();
    m_setAside.clear();
    m_dirty = false;
    QFile file(filePath());
    if (!file.exists())
        return true;
    QByteArray data;
    const bool readable = file.open(QIODevice::ReadOnly);
    if (readable)
        data = file.readAll();
    file.close();
    if (readable && parse(data))
        return true;

    m_entries.clear();
    m_wearing.clear();
    // Moved out of the way before anything is written over it, so what was in it can still be looked at.
    QString target = filePath() + QStringLiteral(".bad");
    for (int attempt = 1; QFile::exists(target); attempt++)
        target = filePath() + QStringLiteral(".%1.bad").arg(attempt);
    if (QFile::rename(filePath(), target))
        m_setAside = target;
    qWarning() << "The skin history" << filePath() << "could not be read; starting it again." << m_setAside;
    return false;
}

bool SkinHistory::parse(const QByteArray& data)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    if (!root.value("entries").isArray())
        return false;
    QList<HistoryEntry> entries;
    for (const QJsonValue& value : root.value("entries").toArray()) {
        const QJsonObject o = value.toObject();
        HistoryEntry entry;
        entry.key = o.value("key").toString();
        // An entry without its picture has nothing to show or put back on.
        if (entry.key.isEmpty() || !QFile::exists(picturePath(entry.key)))
            continue;
        entry.textureHash = o.value("texture").toString();
        entry.slim = o.value("slim").toBool();
        entry.legacy = o.value("legacy").toBool();
        entry.capeId = o.value("cape").toString();
        entry.name = o.value("name").toString();
        entry.firstSeen = static_cast<qint64>(o.value("firstSeen").toDouble());
        entry.lastOn = static_cast<qint64>(o.value("lastOn").toDouble());
        entry.lastSeen = static_cast<qint64>(o.value("lastSeen").toDouble());
        entry.spells = o.value("spells").toInt();
        for (const QJsonValue& s : o.value("sources").toArray()) {
            const QJsonObject so = s.toObject();
            const QString kind = so.value("kind").toString();
            if (!kind.isEmpty())
                entry.sources.append({ kind, so.value("detail").toString(), static_cast<qint64>(so.value("when").toDouble()) });
        }
        if (std::none_of(entries.begin(), entries.end(), [&](const HistoryEntry& e) { return e.key == entry.key; }))
            entries.append(entry);
    }
    m_entries = entries;
    m_wearing = root.value("wearing").toString();
    sort();
    return true;
}

QByteArray SkinHistory::serialize() const
{
    QJsonArray list;
    for (const HistoryEntry& entry : m_entries) {
        QJsonArray sources;
        for (const HistorySource& s : entry.sources)
            sources.append(QJsonObject{ { "kind", s.kind }, { "detail", s.detail }, { "when", double(s.when) } });
        QJsonObject o{ { "key", entry.key },
                       { "slim", entry.slim },
                       { "firstSeen", double(entry.firstSeen) },
                       { "lastOn", double(entry.lastOn) },
                       { "lastSeen", double(entry.lastSeen) },
                       { "spells", entry.spells },
                       { "sources", sources } };
        if (!entry.textureHash.isEmpty())
            o.insert("texture", entry.textureHash);
        if (entry.legacy)
            o.insert("legacy", true);
        if (!entry.capeId.isEmpty())
            o.insert("cape", entry.capeId);
        if (!entry.name.isEmpty())
            o.insert("name", entry.name);
        list.append(o);
    }
    return QJsonDocument(QJsonObject{ { "version", FormatVersion }, { "wearing", m_wearing }, { "entries", list } }).toJson(QJsonDocument::Compact);
}

bool SkinHistory::writeWhole(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

bool SkinHistory::save()
{
    if (!m_dirty)
        return true;
    if (!writeWhole(filePath(), serialize()))
        return false;
    m_dirty = false;
    return true;
}

bool SkinHistory::keepPicture(const QString& key, const QByteArray& png)
{
    const QString path = picturePath(key);
    if (QFile::exists(path))
        return true;
    return writeWhole(path, png);
}

void SkinHistory::sort()
{
    // Undated ones go last: whatever Portal saw is more certain than a file another launcher kept.
    std::stable_sort(m_entries.begin(), m_entries.end(), [](const HistoryEntry& a, const HistoryEntry& b) {
        if (a.dated() != b.dated())
            return a.dated();
        if (a.dated())
            return a.lastSeen > b.lastSeen;
        const auto kept = [](const HistoryEntry& e) {
            qint64 out = 0;
            for (const HistorySource& s : e.sources)
                out = qMax(out, s.when);
            return out;
        };
        return kept(a) > kept(b);
    });
}

void SkinHistory::trim()
{
    // The oldest go first; they are at the end once sorted.
    while (m_entries.size() > MaxEntries) {
        QFile::remove(picturePath(m_entries.constLast().key));
        m_entries.removeLast();
    }
}

bool SkinHistory::sawWorn(const QByteArray& png, const QString& textureUrl, bool slim, const QString& capeId, qint64 at, const QString& how)
{
    const Check check = checkData(png);
    if (!check.ok)
        return false;
    const QString key = pictureDigest(png);
    if (key.isEmpty())
        return false;
    int i = indexOf(key);
    if (i < 0) {
        if (!keepPicture(key, png))
            return false;
        HistoryEntry entry;
        entry.key = key;
        entry.legacy = check.legacy;
        m_entries.prepend(entry);
        i = 0;
    }
    HistoryEntry& entry = m_entries[i];
    const bool again = m_wearing != key;
    const bool changedLook = entry.slim != slim || entry.capeId != capeId;
    const qint64 before = entry.lastSeen;
    if (again) {
        entry.spells++;
        entry.lastOn = at;
        if (entry.firstSeen == 0)
            entry.firstSeen = at;
    }
    entry.lastSeen = qMax(entry.lastSeen, at);
    entry.slim = slim;
    entry.capeId = capeId;
    const QString hash = textureHashOf(textureUrl);
    if (!hash.isEmpty())
        entry.textureHash = hash;
    if (!entry.hasSource(QStringLiteral("portal")))
        entry.sources.prepend({ QStringLiteral("portal"), how, at });
    m_wearing = key;
    sort();
    trim();
    const bool worth = again || changedLook || before == 0 || at - before >= QuietMs;
    if (worth)
        m_dirty = true;
    return worth;
}

bool SkinHistory::addFound(const QByteArray& png, bool slim, const QString& kind, const QString& detail, const QString& name, qint64 keptSince)
{
    const Check check = checkData(png);
    if (!check.ok)
        return false;
    const QString key = pictureDigest(png);
    if (key.isEmpty())
        return false;
    int i = indexOf(key);
    if (i < 0) {
        if (!keepPicture(key, png))
            return false;
        HistoryEntry entry;
        entry.key = key;
        entry.slim = slim;
        entry.legacy = check.legacy;
        m_entries.append(entry);
        i = int(m_entries.size()) - 1;
    }
    HistoryEntry& entry = m_entries[i];
    if (entry.hasSource(kind, detail))
        return false;
    entry.sources.append({ kind, detail, keptSince });
    if (entry.name.isEmpty())
        entry.name = name.trimmed();
    sort();
    trim();
    m_dirty = true;
    return true;
}

QList<SkinHistory::Taken> SkinHistory::remove(const QStringList& keys)
{
    QList<Taken> out;
    for (const QString& key : keys) {
        const int i = indexOf(key);
        if (i < 0)
            continue;
        QFile file(picturePath(key));
        const QByteArray png = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        file.close();
        const bool worn = m_wearing == key;
        out.append({ m_entries.takeAt(i), png, worn });
        QFile::remove(picturePath(key));
        // Seen again later, it starts a new spell rather than carrying on the one that was taken out.
        if (worn)
            m_wearing.clear();
    }
    if (!out.isEmpty())
        m_dirty = true;
    return out;
}

QList<SkinHistory::Taken> SkinHistory::clear()
{
    QStringList keys;
    for (const HistoryEntry& entry : std::as_const(m_entries))
        keys.append(entry.key);
    return remove(keys);
}

void SkinHistory::restore(const QList<Taken>& taken)
{
    for (const Taken& t : taken) {
        if (indexOf(t.entry.key) >= 0 || t.png.isEmpty() || !keepPicture(t.entry.key, t.png))
            continue;
        m_entries.append(t.entry);
        // Undone straight away, the spell it was in carries on.
        if (t.wearing && m_wearing.isEmpty())
            m_wearing = t.entry.key;
        m_dirty = true;
    }
    sort();
}

}  // namespace Wardrobe
