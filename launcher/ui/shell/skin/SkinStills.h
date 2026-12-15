// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - Minecraft Launcher
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <QColor>
#include <QImage>
#include <QObject>
#include <QQuickImageProvider>
#include <QQuickRhiItem>
#include <QSize>
#include <QUrl>
#include <QVariantMap>

#include <functional>

#include "SkinFrame.h"

// Skins as pictures. A list of hundreds of figures cannot each be a live 3D
// view, so each one is drawn once by the same renderer into an image at the
// size it is shown, kept by what the skin looks like, and handed to an
// ordinary Image as `image://skinstill/...`.
//
// The drawing happens on the render thread, a few pictures per frame, so a
// page that asks for forty of them never stalls on any one frame.
namespace SkinKit {

struct StillSpec {
    QUrl skin;
    QUrl cape;
    QColor mannequin;  // when valid, a flat figure in this color instead of a skin file
    qint64 stamp = 0;  // when the files last changed, so a skin saved over itself gets a new picture
    bool slim = false;
    QSize size;  // as shown, in device independent pixels
    float yaw = 24;
    float pitch = 7;
    float zoom = 1;
    bool floor = false;     // frame the figure with room for the ground round its feet
    bool pedestal = false;  // and draw that ground
    bool figure = true;
    bool shadow = true;
    bool bust = false;  // head and shoulders only, the head turned a little toward the viewer
    QColor shadowColor = QColor(0, 0, 0, 150);
    QColor rimColor = QColor(210, 200, 255);
    QColor floorColor = QColor(0x1b, 0x17, 0x26);

    QString id() const;
    static StillSpec fromId(const QString& id);
};

// Draws one frame exactly as given into a picture of `pixels`, off screen, and hands it
// to `done` on the GUI thread (a null image when it could not be drawn). `back` is the
// cape or wing texture the frame needs, null for none.
void drawPhoto(const SkinFrame& frame, const LookPtr& look, const QImage& back, const QSize& pixels, std::function<void(const QImage&)> done);

// Lets go of the pictures kept for reuse, as the launcher does beside a running game.
void releaseStills();

}  // namespace SkinKit

// The part of this that QML calls: turns what a card knows into an image URL.
class SkinStills : public QObject {
    Q_OBJECT

   public:
    explicit SkinStills(QObject* parent = nullptr) : QObject(parent) {}

    // Keys: file, cape, slim, width, height, yaw, pitch, zoom, floor, pedestal, figure, shadow, bust,
    // mannequin, shadowColor, rimColor, floorColor.
    Q_INVOKABLE QUrl url(const QVariantMap& options) const;
};

class SkinStillProvider : public QQuickAsyncImageProvider {
   public:
    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;
};

// `image://capeface/<file address>`: the outside face of a cape, whatever its resolution, first frame if it has several.
class SkinCapeProvider : public QQuickImageProvider {
   public:
    SkinCapeProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
};

// The invisible item that gives the stills a place on the render thread.
class SkinStillHost : public QQuickRhiItem {
    Q_OBJECT

   public:
    explicit SkinStillHost(QQuickItem* parent = nullptr);

   protected:
    QQuickRhiItemRenderer* createRenderer() override;
};
