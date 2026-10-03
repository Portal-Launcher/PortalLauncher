// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QQuickImageProvider>

namespace Portal {

// image://icon/<key> gives the launcher's instance icon for that key, at the
// size the item asks for. The query string is ignored; it only exists so a
// changed icon gets a new URL and QML reloads it.
class IconImageProvider : public QQuickImageProvider {
   public:
    IconImageProvider();
    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) override;
};

// image://face/<profile id> gives the head of a Minecraft account's skin.
class FaceImageProvider : public QQuickImageProvider {
   public:
    FaceImageProvider();
    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) override;
};

}  // namespace Portal
