// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QImage>
#include <QQuickImageProvider>
#include <QString>
#include <QUrl>

namespace Portal {

// Pictures that live inside an instance: screenshots, world icons, the logo of
// a mod or pack, a server's icon. Loaded on the image threads at the size the
// item asks for, so a long list never decodes more than it shows.
//
//   image://content/file?path=<file>                 a picture on disk
//   image://content/zip?path=<jar, zip or folder>&entry=<name inside>
//   image://content/server?key=<key given to setServerIcon>
class ContentImageProvider : public QQuickImageProvider {
   public:
    ContentImageProvider();
    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

    static QUrl fileUrl(const QString& path);
    static QUrl entryUrl(const QString& container, const QString& entry);
    // The icon of a server, as the base64 text servers.dat stores it in.
    static QUrl serverUrl(const QString& key, const QByteArray& png);

    // A large picture is read once and a small one kept beside the launcher's
    // other cached files, so a 4K screenshot costs its full read only the first
    // time. This keeps the small ones of a picture already in hand, before it is shown.
    static void keepSmall(const QString& path, const QImage& picture);
};

}  // namespace Portal
