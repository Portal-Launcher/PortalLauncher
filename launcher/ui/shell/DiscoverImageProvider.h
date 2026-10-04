// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QObject>
#include <QQuickAsyncImageProvider>
#include <QThread>

#include <functional>

namespace Portal {

// Icons and screenshots for Discover. The id is the picture's web address; the
// first request fetches it into a folder on disk, later ones (and later runs)
// read it from there, and either way it is decoded at the size the page asked
// for on a worker thread, so scrolling a long list never waits on a picture.
class DiscoverImageProvider : public QQuickAsyncImageProvider {
   public:
    DiscoverImageProvider();
    ~DiscoverImageProvider() override;

    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;

    // Where the pictures are kept.
    static QString cacheFolder();
    static QString fileFor(const QString& url);

    class Fetcher;

   private:
    QThread m_thread;
    Fetcher* m_fetcher = nullptr;
    QString m_userAgent;
};

}  // namespace Portal
