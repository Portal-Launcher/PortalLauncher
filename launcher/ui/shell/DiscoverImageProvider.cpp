// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverImageProvider.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QQuickTextureFactory>
#include <QSemaphore>
#include <QThreadPool>

#include <atomic>
#include <memory>

#include "Application.h"
#include "FileSystem.h"
#include "ForeignPicture.h"
#include "discover/DiscoverParse.h"
#include "WebAddress.h"

namespace Portal {

namespace {

// Pictures are read in full the first time and trimmed to the size shown afterwards.
QImage decode(const QString& path, const QSize& wanted)
{
    QImageReader reader(path);
    if (!ForeignPicture::accepts(reader))
        return {};
    reader.setAutoTransform(true);
    const QSize natural = reader.size();
    if (natural.width() > 0 && natural.height() > 0) {
        QSize limit = wanted;
        if (limit.width() > 0 && limit.height() <= 0)
            limit.setHeight(qMax(1, qRound(double(natural.height()) * limit.width() / natural.width())));
        else if (limit.height() > 0 && limit.width() <= 0)
            limit.setWidth(qMax(1, qRound(double(natural.width()) * limit.height() / natural.height())));
        if (limit.width() > 0 && limit.height() > 0 && (natural.width() > limit.width() || natural.height() > limit.height()))
            reader.setScaledSize(natural.scaled(limit, Qt::KeepAspectRatio));
    }
    return reader.read();
}

}  // namespace

// Lives on its own thread with a network access of its own, since the launcher's
// is tied to the window's thread.
class DiscoverImageProvider::Fetcher : public QObject {
   public:
    explicit Fetcher(const QString& userAgent) : m_userAgent(userAgent) {}

    // done(true) when the file is on disk.
    void get(const QString& url, const QString& path, std::function<void(bool)> done)
    {
        // The address is what a site said, and Qt would open a file with it as well.
        if (m_leaving || !isWebAddress(QUrl(url)) || m_failed.value(url) > QDateTime::currentMSecsSinceEpoch()) {
            done(false);
            return;
        }
        if (!m_network)
            m_network = new QNetworkAccessManager(this);
        QNetworkRequest request{ QUrl(url) };
        request.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent.toUtf8());
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(20000);
        QNetworkReply* reply = m_network->get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, url, path, done = std::move(done)] {
            const QByteArray body = reply->readAll();
            const bool ok = reply->error() == QNetworkReply::NoError && !body.isEmpty();
            reply->deleteLater();
            if (ok) {
                QDir().mkpath(QFileInfo(path).absolutePath());
                QFile file(path + QStringLiteral(".part"));
                if (file.open(QIODevice::WriteOnly) && file.write(body) == body.size()) {
                    file.close();
                    QFile::remove(path);
                    done(file.rename(path));
                    return;
                }
            }
            // A picture that is not there is not asked for again for a while.
            m_failed.insert(url, QDateTime::currentMSecsSinceEpoch() + 5 * 60 * 1000);
            done(false);
        });
    }

    void leave()
    {
        m_leaving = true;
        // Each answers its picture with "not available" on the way out.
        for (QNetworkReply* reply : findChildren<QNetworkReply*>())
            reply->abort();
    }

   private:
    bool m_leaving = false;
    QString m_userAgent;
    QNetworkAccessManager* m_network = nullptr;
    QHash<QString, qint64> m_failed;
};

namespace {

class Response : public QQuickImageResponse {
   public:
    Response(DiscoverImageProvider::Fetcher* fetcher, const QString& url, const QSize& wanted) : m_url(url), m_wanted(wanted), m_fetcher(fetcher)
    {
        // Started a turn later, so the engine has connected to `finished` before anything can emit it.
        QMetaObject::invokeMethod(this, [this] { begin(); }, Qt::QueuedConnection);
    }

    QQuickTextureFactory* textureFactory() const override { return m_image.isNull() ? nullptr : QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_error; }
    void cancel() override { m_cancelled = true; }

   private:
    // The engine keeps the response alive until it has said `finished`, so the
    // work below may use `this` right up to that last step and not after it.
    void begin()
    {
        const QString path = DiscoverImageProvider::fileFor(m_url);
        if (QFileInfo::exists(path)) {
            decodeLater(path);
            return;
        }
        // Not on disk yet: the fetcher's thread downloads it, then a worker decodes it.
        QMetaObject::invokeMethod(
            m_fetcher,
            [this, path] {
                m_fetcher->get(m_url, path, [this, path](bool ok) {
                    if (!ok) {
                        fail(QStringLiteral("not available"));
                        return;
                    }
                    decodeLater(path);
                });
            },
            Qt::QueuedConnection);
    }

    // A picture that cannot be had is answered with one clear pixel instead of an
    // error. The page draws its stand-in for that, and a missing screenshot on
    // somebody's project page is not something to warn about.
    void fail(const QString&)
    {
        m_image = QImage(1, 1, QImage::Format_ARGB32_Premultiplied);
        m_image.fill(Qt::transparent);
        emit finished();
    }

    void decodeLater(const QString& path)
    {
        QThreadPool::globalInstance()->start([this, path] {
            if (m_cancelled) {
                m_image = QImage(1, 1, QImage::Format_ARGB32_Premultiplied);
                m_image.fill(Qt::transparent);
                emit finished();
                return;
            }
            m_image = decode(path, m_wanted);
            if (m_image.isNull()) {
                m_image = QImage(1, 1, QImage::Format_ARGB32_Premultiplied);
                m_image.fill(Qt::transparent);
            }
            emit finished();
        });
    }

    QString m_url;
    QSize m_wanted;
    DiscoverImageProvider::Fetcher* m_fetcher;
    QImage m_image;
    QString m_error;
    std::atomic<bool> m_cancelled = false;
};

}  // namespace

DiscoverImageProvider::DiscoverImageProvider() : m_thread(QStringLiteral("discover-images")), m_userAgent(APPLICATION->getUserAgent())
{
    m_fetcher = new Fetcher(m_userAgent);
    m_fetcher->moveToThread(m_thread.get());
}

DiscoverImageProvider::~DiscoverImageProvider()
{
    leave();
    // A thread that would not stop keeps its fetcher.
    if (m_threadEnded)
        delete m_fetcher;
}

void DiscoverImageProvider::leave()
{
    if (!m_thread.get())
        return;
    const auto told = std::make_shared<QSemaphore>();
    QMetaObject::invokeMethod(
        m_fetcher,
        [fetcher = m_fetcher, told] {
            fetcher->leave();
            told->release();
        },
        Qt::QueuedConnection);
    (void)told->tryAcquire(1, 2000);
    // The fetcher stays until the last picture has let go of this: one asked for from here on is simply never answered.
    m_threadEnded = m_thread.stop();
}

QQuickImageResponse* DiscoverImageProvider::requestImageResponse(const QString& id, const QSize& requestedSize)
{
    return new Response(m_fetcher, Discovery::remoteImageUrl(id), requestedSize);
}

QString DiscoverImageProvider::cacheFolder()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("discover-images"));
}

QString DiscoverImageProvider::fileFor(const QString& url)
{
    const QString name = QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex());
    return QDir(cacheFolder()).filePath(name);
}

}  // namespace Portal
