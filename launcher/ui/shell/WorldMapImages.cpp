// SPDX-License-Identifier: GPL-3.0-only
#include "WorldMapImages.h"

#include <QHash>
#include <QMutex>
#include <QQuickTextureFactory>
#include <QStringList>
#include <QThread>

#include <algorithm>
#include <atomic>

#include "worldspace/MapBook.h"

namespace Portal {

namespace {

QMutex s_lock;
QHash<QString, std::weak_ptr<WorldSpace::MapBook>> s_books;

std::shared_ptr<WorldSpace::MapBook> bookOf(const QString& name)
{
    const QMutexLocker locked(&s_lock);
    return s_books.value(name).lock();
}

class Response : public QQuickImageResponse {
   public:
    // On a worker. The engine keeps the response until it has said `finished`.
    void run(const QStringList& steps)
    {
        if (!m_cancelled && steps.size() >= 6) {
            if (const auto book = bookOf(steps.at(0))) {
                const auto layer = steps.at(2) == QLatin1String("size") ? WorldSpace::Layer::Size
                                   : steps.at(2) == QLatin1String("lived") ? WorldSpace::Layer::Lived
                                                                           : WorldSpace::Layer::Land;
                m_image = book->tile(steps.at(1).toInt(), layer, steps.at(3).toInt(), steps.at(4).toInt(), steps.at(5).toInt());
            }
        }
        // Nothing there yet is a clear picture and no error.
        if (m_image.isNull()) {
            m_image = QImage(1, 1, QImage::Format_ARGB32_Premultiplied);
            m_image.fill(Qt::transparent);
        }
        emit finished();
    }

    QQuickTextureFactory* textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    void cancel() override { m_cancelled = true; }

   private:
    QImage m_image;
    std::atomic_bool m_cancelled{ false };
};

}  // namespace

WorldMapImages::WorldMapImages()
{
    m_pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 1, 4));
    m_pool.setThreadPriority(QThread::LowPriority);
}

WorldMapImages::~WorldMapImages()
{
    m_pool.waitForDone();
}

QQuickImageResponse* WorldMapImages::requestImageResponse(const QString& id, const QSize&)
{
    auto* response = new Response;
    // A turn later, so the engine listens for `finished` before anything can say it.
    QMetaObject::invokeMethod(
        response, [this, response, steps = id.split(QLatin1Char('/'))] { m_pool.start([response, steps] { response->run(steps); }); }, Qt::QueuedConnection);
    return response;
}

QString WorldMapImages::lend(const std::shared_ptr<WorldSpace::MapBook>& book)
{
    static int s_count = 0;
    const QMutexLocker locked(&s_lock);
    s_books.removeIf([](const QHash<QString, std::weak_ptr<WorldSpace::MapBook>>::iterator it) { return it->expired(); });
    const QString name = QString::number(++s_count);
    s_books.insert(name, book);
    return name;
}

}  // namespace Portal
