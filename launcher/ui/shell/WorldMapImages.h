// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QQuickAsyncImageProvider>
#include <QThreadPool>

#include <memory>

namespace WorldSpace {
class MapBook;
class SeedMap;
}

namespace Portal {

// The pictures of a world's map: image://worldmap/<map>/<dimension>/<layer>/<level>/<x>/<z>/<how often it changed>.
// Drawn on threads of their own, so moving over a map of any size never waits for one.
class WorldMapImages : public QQuickAsyncImageProvider {
   public:
    WorldMapImages();
    ~WorldMapImages() override;
    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;

    // Makes a map known under a name, for as long as whoever holds it does.
    static QString lend(const std::shared_ptr<WorldSpace::MapBook>& book);
    // What a seed gives, drawn as the layer "seed". <dimension> is a WorldSpace::Ground.
    static QString lend(const std::shared_ptr<WorldSpace::SeedMap>& seed);

   private:
    QThreadPool m_pool;
};

}  // namespace Portal
