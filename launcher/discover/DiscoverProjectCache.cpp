// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverProjectCache.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <algorithm>

namespace Discovery {

namespace {

// In front of every file, so a file that is something else is never unpacked.
const QByteArray kMagic = QByteArrayLiteral("PDC1");
const QString kPattern = QStringLiteral("p_*.bin");

QByteArray unpack(const QByteArray& stored)
{
    if (!stored.startsWith(kMagic))
        return {};
    return qUncompress(stored.mid(kMagic.size()));
}

}  // namespace

ProjectCache::ProjectCache(const QString& folder, qint64 capBytes) : m_folder(folder), m_cap(std::max<qint64>(0, capBytes)) {}

QString ProjectCache::fileFor(const QString& key, const QString& part) const
{
    // Keys hold what a file name may not (a CurseForge key has a colon), so the name is a digest.
    const QByteArray digest = QCryptographicHash::hash((key + QLatin1Char('\n') + part).toUtf8(), QCryptographicHash::Sha1).toHex().left(32);
    return QDir(m_folder).filePath(QStringLiteral("p_") + QString::fromLatin1(digest) + QStringLiteral(".bin"));
}

QByteArray ProjectCache::read(const QString& key, const QString& part, qint64* savedAt) const
{
    QFile file(fileFor(key, part));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray body = unpack(file.readAll());
    if (savedAt)
        *savedAt = body.isEmpty() ? 0 : QFileInfo(file).lastModified().toMSecsSinceEpoch();
    return body;
}

bool ProjectCache::store(const QString& key, const QString& part, const QByteArray& body) const
{
    if (body.isEmpty())
        return false;
    const QString path = fileFor(key, part);
    {
        QFile kept(path);
        if (kept.open(QIODevice::ReadOnly) && unpack(kept.readAll()) == body) {
            kept.close();
            // The same answer again: the copy is as fresh as now, and it is one somebody keeps
            // opening, so it is the last to go when the folder is trimmed.
            if (kept.open(QIODevice::ReadWrite | QIODevice::ExistingOnly))
                static_cast<void>(kept.setFileTime(QDateTime::currentDateTimeUtc(), QFileDevice::FileModificationTime));
            return false;
        }
    }
    QDir().mkpath(m_folder);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return true;
    file.write(kMagic + qCompress(body, 3));
    // A copy that could not be kept is only a slower open next time.
    static_cast<void>(file.commit());
    return true;
}

qint64 ProjectCache::size() const
{
    qint64 total = 0;
    const QFileInfoList files = QDir(m_folder).entryInfoList({ kPattern }, QDir::Files);
    for (const QFileInfo& info : files)
        total += info.size();
    return total;
}

qint64 ProjectCache::trim() const
{
    QFileInfoList files = QDir(m_folder).entryInfoList({ kPattern }, QDir::Files);
    qint64 total = 0;
    for (const QFileInfo& info : std::as_const(files))
        total += info.size();
    if (total <= m_cap)
        return total;
    // Oldest first; two written in the same instant go by name, so the order is always the same.
    std::sort(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
        const QDateTime left = a.lastModified();
        const QDateTime right = b.lastModified();
        return left == right ? a.fileName() < b.fileName() : left < right;
    });
    // A little under the cap, so the next few answers do not each start another sweep.
    const qint64 goal = m_cap - m_cap / 10;
    for (const QFileInfo& info : std::as_const(files)) {
        if (total <= goal)
            break;
        if (QFile::remove(info.absoluteFilePath()))
            total -= info.size();
    }
    return total;
}

}  // namespace Discovery
