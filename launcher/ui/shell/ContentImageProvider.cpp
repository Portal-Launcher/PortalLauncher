// SPDX-License-Identifier: GPL-3.0-only
#include "ContentImageProvider.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QMutex>
#include <QMutexLocker>
#include <QSaveFile>
#include <QThread>
#include <QThreadPool>
#include <QUrlQuery>

#include <atomic>
#include <memory>

#include "Application.h"
#include "FileSystem.h"
#include "ForeignPicture.h"
#include "archive/ArchiveReader.h"

namespace Portal {

namespace {

QMutex s_serverLock;
QHash<QString, QByteArray> s_serverIcons;

QUrl make(const QString& what, const QList<QPair<QString, QString>>& items, const QString& provider = QStringLiteral("content"))
{
    QUrl url;
    url.setScheme(QStringLiteral("image"));
    url.setHost(provider);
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
    if (!ForeignPicture::accepts(reader))
        return {};
    reader.setAutoTransform(true);
    const QSize full = reader.size();
    if (full.isValid() && wanted.isValid() && (full.width() > wanted.width() || full.height() > wanted.height()))
        reader.setScaledSize(full.scaled(wanted, Qt::KeepAspectRatio));
    return reader.read();
}

// A screenshot is a few megabytes of PNG, and reading one takes a good part of
// a second however small it is shown. So the first time a large picture is
// wanted small, the small picture is kept, and after that it is the one read.
QMutex s_smallLock;
QString s_smallFolder;

// The widths small pictures are kept at.
const int s_widths[] = { 480, 960, 1920 };
// Pictures under this many pixels are quick to read as they are.
const qint64 s_largeFrom = 1500000;
// The folder is trimmed back to the second figure once it passes the first.
const qint64 s_folderLimit = 256ll * 1024 * 1024;
const qint64 s_folderKeeps = 160ll * 1024 * 1024;

QString smallFolder()
{
    QMutexLocker lock(&s_smallLock);
    return s_smallFolder;
}

// Zero when the picture is read as it is.
int keptWidth(const QSize& full, int shownWidth)
{
    if (qint64(full.width()) * full.height() < s_largeFrom)
        return 0;
    for (int width : s_widths) {
        if (width >= shownWidth)
            return width < full.width() ? width : 0;
    }
    return 0;
}

// Named for the file as it is now, so a picture that changes gets a new one.
QString smallFile(const QString& folder, const QFileInfo& source, int width)
{
    const QString key =
        QStringLiteral("%1|%2|%3|%4").arg(source.absoluteFilePath()).arg(source.lastModified().toMSecsSinceEpoch()).arg(source.size()).arg(width);
    return QDir(folder).filePath(QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex()));
}

bool seeThrough(const QImage& image)
{
    if (!image.hasAlphaChannel())
        return false;
    const QImage plain = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < plain.height(); ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(plain.constScanLine(y));
        for (int x = 0; x < plain.width(); ++x) {
            if (qAlpha(row[x]) != 255)
                return true;
        }
    }
    return false;
}

void keep(const QImage& small, const QString& file)
{
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly))
        return;
    // A picture with holes in it keeps them; anything else is a photograph of a game.
    const bool saved = seeThrough(small) ? small.save(&out, "PNG") : small.convertToFormat(QImage::Format_RGB888).save(&out, "JPG", 92);
    if (saved)
        out.commit();
    else
        out.cancelWriting();
}

QSize widthOf(const QSize& full, int width)
{
    return QSize(width, qMax(1, qRound(double(full.height()) * width / full.width())));
}

// What a picture of this size comes to inside the size asked for, or nothing when it already fits.
QSize shownSize(const QSize& full, const QSize& wanted)
{
    if (full.width() <= 0 || full.height() <= 0)
        return {};
    QSize limit = wanted;
    if (limit.width() <= 0 && limit.height() <= 0)
        return {};
    if (limit.width() <= 0)
        limit.setWidth(full.width());
    if (limit.height() <= 0)
        limit.setHeight(full.height());
    if (full.width() <= limit.width() && full.height() <= limit.height())
        return {};
    const QSize shown = full.scaled(limit, Qt::KeepAspectRatio);
    return QSize(qMax(1, shown.width()), qMax(1, shown.height()));
}

QImage readFile(const QString& path, const QSize& wanted)
{
    QImageReader reader(path);
    if (!ForeignPicture::accepts(reader))
        return {};
    reader.setAutoTransform(true);
    const QSize full = reader.size();
    const QSize shown = shownSize(full, wanted);
    if (!shown.isValid())
        return reader.read();

    const QString folder = smallFolder();
    const int width = folder.isEmpty() ? 0 : keptWidth(full, shown.width());
    if (width == 0) {
        reader.setScaledSize(shown);
        return reader.read();
    }

    const QString file = smallFile(folder, QFileInfo(path), width);
    if (QFileInfo::exists(file)) {
        QImageReader kept(file);
        if (kept.size().width() > shown.width())
            kept.setScaledSize(shown);
        const QImage image = kept.read();
        if (!image.isNull())
            return image;
    }
    reader.setScaledSize(widthOf(full, width));
    const QImage small = reader.read();
    if (small.isNull())
        return small;
    keep(small, file);
    return small.width() > shown.width() ? small.scaled(shown, Qt::IgnoreAspectRatio, Qt::SmoothTransformation) : small;
}

// Oldest first, until the folder is back under what it keeps.
void trim(const QString& folder)
{
    const QFileInfoList files = QDir(folder).entryInfoList(QDir::Files, QDir::Time | QDir::Reversed);
    qint64 total = 0;
    for (const QFileInfo& file : files)
        total += file.size();
    if (total <= s_folderLimit)
        return;
    for (const QFileInfo& file : files) {
        if (total <= s_folderKeeps)
            break;
        if (QFile::remove(file.absoluteFilePath()))
            total -= file.size();
    }
}

}  // namespace

ContentImageProvider::ContentImageProvider() : QQuickImageProvider(QQuickImageProvider::Image)
{
    const QString folder = FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("pictures"));
    {
        QMutexLocker lock(&s_smallLock);
        s_smallFolder = folder;
    }
    QThreadPool::globalInstance()->start([folder] { trim(folder); });
}

void ContentImageProvider::keepSmall(const QString& path, const QImage& picture)
{
    const QString folder = smallFolder();
    if (folder.isEmpty() || picture.isNull())
        return;
    const QFileInfo source(path);
    // The two a cover is shown at: a card, and the top of the instance's page.
    for (int width : { 960, 1920 }) {
        if (keptWidth(picture.size(), width) != width)
            continue;
        const QString file = smallFile(folder, source, width);
        if (!QFileInfo::exists(file))
            keep(picture.scaled(widthOf(picture.size(), width), Qt::IgnoreAspectRatio, Qt::SmoothTransformation), file);
    }
}

QUrl ContentImageProvider::fileUrl(const QString& path)
{
    return make(QStringLiteral("file"), { { QStringLiteral("path"), path } });
}

QUrl ContentImageProvider::shotUrl(const QString& path)
{
    return make(QStringLiteral("file"), { { QStringLiteral("path"), path } }, QStringLiteral("shot"));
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
    // A new icon under the same key gets a new address, or the page keeps the picture it has.
    return make(QStringLiteral("server"), { { QStringLiteral("key"), key }, { QStringLiteral("v"), QString::number(qHash(png), 16) } });
}

QImage ContentImageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize)
{
    const qsizetype cut = id.indexOf(QLatin1Char('?'));
    const QString what = cut < 0 ? id : id.left(cut);
    const QUrlQuery query(cut < 0 ? QString() : id.mid(cut + 1));
    auto value = [&query](const QString& key) { return query.queryItemValue(key, QUrl::FullyDecoded); };

    QImage image;
    if (what == QLatin1String("file")) {
        image = readFile(value(QStringLiteral("path")), requestedSize);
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
            zip.takeWhatIsThere();
            bytes = zip.readFile(entry).value_or(QByteArray());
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

namespace {

class ShotResponse : public QQuickImageResponse {
   public:
    // Shared with the thread that reads: the engine may drop the answer while it is still being made.
    struct Job {
        QMutex lock;
        ShotResponse* response = nullptr;
        std::atomic_bool cancelled = false;
        QImage image;
    };

    ShotResponse() : m_job(std::make_shared<Job>()) { m_job->response = this; }
    ~ShotResponse() override
    {
        const QMutexLocker lock(&m_job->lock);
        m_job->response = nullptr;
    }

    std::shared_ptr<Job> job() const { return m_job; }
    void cancel() override { m_job->cancelled = true; }
    QQuickTextureFactory* textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_job->image); }
    QString errorString() const override { return m_job->image.isNull() ? QStringLiteral("The picture could not be read") : QString(); }

   private:
    std::shared_ptr<Job> m_job;
};

}  // namespace

ShotImageProvider::ShotImageProvider()
{
    m_pool.setMaxThreadCount(qBound(2, QThread::idealThreadCount() / 2, 4));
    m_pool.setThreadPriority(QThread::LowPriority);
}

ShotImageProvider::~ShotImageProvider()
{
    m_pool.clear();
    m_pool.waitForDone();
}

QQuickImageResponse* ShotImageProvider::requestImageResponse(const QString& id, const QSize& requestedSize)
{
    const QUrlQuery query(id.section(QLatin1Char('?'), 1));
    const QString path = query.queryItemValue(QStringLiteral("path"), QUrl::FullyDecoded);
    auto* response = new ShotResponse;
    m_pool.start([job = response->job(), path, requestedSize] {
        if (!job->cancelled)
            job->image = readFile(path, requestedSize);
        // Said in every case: the engine keeps a cancelled one until it is.
        const QMutexLocker lock(&job->lock);
        if (job->response)
            QMetaObject::invokeMethod(job->response, &QQuickImageResponse::finished, Qt::QueuedConnection);
    });
    return response;
}

}  // namespace Portal
