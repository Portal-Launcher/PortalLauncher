// SPDX-License-Identifier: GPL-3.0-only
#include "ContentImageProvider.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QMutex>
#include <QMutexLocker>
#include <QUrlQuery>

#include "archive/ArchiveReader.h"

namespace Portal {

namespace {

QMutex s_serverLock;
QHash<QString, QByteArray> s_serverIcons;

QUrl make(const QString& what, const QList<QPair<QString, QString>>& items)
{
    QUrl url;
    url.setScheme(QStringLiteral("image"));
    url.setHost(QStringLiteral("content"));
    url.setPath(QLatin1Char('/') + what);
    QUrlQuery query;
    for (const auto& item : items)
        query.addQueryItem(item.first, QString::fromUtf8(QUrl::toPercentEncoding(item.second)));
    url.setQuery(query);
    return url;
}

QImage decode(QIODevice* device, const QSize& wanted)
{
    QImageReader reader(device);
    reader.setAutoTransform(true);
    const QSize full = reader.size();
    if (full.isValid() && wanted.isValid() && (full.width() > wanted.width() || full.height() > wanted.height()))
        reader.setScaledSize(full.scaled(wanted, Qt::KeepAspectRatio));
    return reader.read();
}

}  // namespace

ContentImageProvider::ContentImageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QUrl ContentImageProvider::fileUrl(const QString& path)
{
    return make(QStringLiteral("file"), { { QStringLiteral("path"), path } });
}

QUrl ContentImageProvider::entryUrl(const QString& container, const QString& entry)
{
    return make(QStringLiteral("zip"), { { QStringLiteral("path"), container }, { QStringLiteral("entry"), entry } });
}

QUrl ContentImageProvider::serverUrl(const QString& key, const QByteArray& png)
{
    {
        QMutexLocker lock(&s_serverLock);
        s_serverIcons.insert(key, png);
    }
    return make(QStringLiteral("server"), { { QStringLiteral("key"), key } });
}

QImage ContentImageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
    const qsizetype cut = id.indexOf(QLatin1Char('?'));
    const QString what = cut < 0 ? id : id.left(cut);
    const QUrlQuery query(cut < 0 ? QString() : id.mid(cut + 1));
    auto value = [&query](const QString& key) { return query.queryItemValue(key, QUrl::FullyDecoded); };

    QImage image;
    if (what == QLatin1String("file")) {
        QImageReader reader(value(QStringLiteral("path")));
        reader.setAutoTransform(true);
        const QSize full = reader.size();
        if (full.isValid() && requestedSize.isValid() && (full.width() > requestedSize.width() || full.height() > requestedSize.height()))
            reader.setScaledSize(full.scaled(requestedSize, Qt::KeepAspectRatio));
        image = reader.read();
    } else if (what == QLatin1String("zip")) {
        const QString path = value(QStringLiteral("path"));
        const QString entry = value(QStringLiteral("entry"));
        QByteArray bytes;
        if (QFileInfo(path).isDir()) {
            QFile file(QDir(path).filePath(entry));
            if (file.open(QIODevice::ReadOnly))
                bytes = file.readAll();
        } else {
            MMCZip::ArchiveReader zip(path);
            if (auto file = zip.goToFile(entry))
                bytes = file->readAll();
        }
        if (!bytes.isEmpty()) {
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::ReadOnly);
            image = decode(&buffer, requestedSize);
        }
    } else if (what == QLatin1String("server")) {
        QByteArray bytes;
        {
            QMutexLocker lock(&s_serverLock);
            bytes = s_serverIcons.value(value(QStringLiteral("key")));
        }
        if (!bytes.isEmpty()) {
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::ReadOnly);
            image = decode(&buffer, requestedSize);
        }
    }
    if (size)
        *size = image.size();
    return image;
}

}  // namespace Portal
