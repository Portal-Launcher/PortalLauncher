// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

#include "worldspace/SeedCheck.h"
#include "worldspace/SeedMap.h"

namespace Portal {

class InstanceItem;

// What a seed gives: of a world in saves/, or one somebody typed. Nothing is worked out before `on`, because it gives
// away what a player would rather find. Without a world it is also the view a WorldMap draws.
class SeedView : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY targetChanged)
    // The world's folder in saves/; empty to look at `seed` by itself.
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY targetChanged)
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY targetChanged)

    // "off", "reading", "ready", or why there is nothing: "version", "flat", "seed" (the world does not say), "none"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString seed READ seed NOTIFY changed)
    Q_PROPERTY(QString minecraft READ minecraft NOTIFY changed)
    // The name its pictures go by, see WorldMapImages.
    Q_PROPERTY(QString pictures READ pictures NOTIFY changed)

    // For a WorldMap without a world.
    Q_PROPERTY(QString map READ map CONSTANT)
    Q_PROPERTY(QVariantList dimensions READ dimensions NOTIFY changed)

    // The nearest of each kind, as look() asked: [{ kind, name, icon, x, z, where, seen }]
    Q_PROPERTY(QVariantList places READ places NOTIFY placesChanged)
    Q_PROPERTY(bool looking READ looking NOTIFY placesChanged)
    // All of one kind in a part of the map, as mark() asked: [{ x, z, icon, seen }]
    Q_PROPERTY(QVariantList marks READ marks NOTIFY marksChanged)

    Q_PROPERTY(bool searching READ searching NOTIFY searchMoved)
    Q_PROPERTY(int tried READ tried NOTIFY searchMoved)

   public:
    explicit SeedView(QObject* parent = nullptr);
    ~SeedView() override;

    static void registerTypes(const char* uri);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QString folder() const { return m_folder; }
    void setFolder(const QString& folder);
    bool on() const { return m_on; }
    void setOn(bool on);

    QString state() const { return m_state; }
    QString seed() const { return m_map ? QString::number(m_map->seed()) : QString(); }
    QString minecraft() const { return m_minecraft; }
    QString pictures() const { return m_pictures; }
    QString map() const { return {}; }
    QVariantList dimensions() const { return m_dimensions; }
    QVariantList places() const { return m_places; }
    bool looking() const { return m_looking; }
    QVariantList marks() const { return m_marks; }
    bool searching() const { return m_search != nullptr; }
    int tried() const;

    // The number of a dimension in the pictures, -1 for one that no seed explains.
    Q_INVOKABLE int ground(const QString& dimension) const;
    // How the world's own land compares: "same", "partly", "moved", "different", "untested".
    Q_INVOKABLE QString agreement(const QString& dimension) const;
    // The nearest of each kind from a block. `fresh`: only where nobody has been.
    Q_INVOKABLE void look(const QString& dimension, double x, double z, bool fresh);
    Q_INVOKABLE void mark(const QString& dimension, const QString& kind, double x0, double z0, double x1, double z1);
    Q_INVOKABLE void unmark();
    // "Cherry Grove"
    Q_INVOKABLE QString biome(const QString& dimension, double x, double z) const;
    Q_INVOKABLE void copy(const QString& text, const QString& said);

    // A seed as it is typed into the game, and one nobody chose.
    Q_INVOKABLE void type(const QString& seed);
    Q_INVOKABLE void roll();
    // What a search can ask for in this version: [{ value, label, icon }]
    Q_INVOKABLE QVariantList wishes() const;
    Q_INVOKABLE QVariantList biomes() const;
    // Tries seeds until one has all of it within `reach` blocks of spawn. It is then the one shown.
    Q_INVOKABLE void search(const QStringList& kinds, const QString& biome, int reach);
    Q_INVOKABLE void stopSearch();

    // For a WorldMap without a world: there is nothing under the pointer to say but the biome.
    Q_INVOKABLE QVariantMap at(int, double, double) const { return {}; }

   signals:
    void targetChanged();
    void changed();
    void placesChanged();
    void marksChanged();
    void searchMoved();
    void found();
    void regionReady(int dimension, int x, int z);

   private:
    // What is known of a world once it was read. Never changed after, so threads share it.
    struct Known {
        QHash<QString, WorldSpace::SeedAgreement> agreements;
        QHash<QString, WorldSpace::Trodden> trodden;
    };
    struct Search;

    void begin();
    void take(const std::shared_ptr<WorldSpace::SeedMap>& map);
    void drop();

    QPointer<InstanceItem> m_item;
    QString m_folder;
    bool m_on = false;
    QString m_state = QStringLiteral("off");
    QString m_minecraft;
    QString m_pictures;
    std::shared_ptr<WorldSpace::SeedMap> m_map;
    std::shared_ptr<const Known> m_known;
    QVariantList m_dimensions;
    QVariantList m_places;
    QVariantList m_marks;
    bool m_looking = false;
    // The work going on; asking again tells the old one to stop.
    std::shared_ptr<std::atomic_bool> m_reading;
    std::shared_ptr<std::atomic_bool> m_lookingStop;
    std::shared_ptr<std::atomic_bool> m_markingStop;
    std::shared_ptr<Search> m_search;
    QTimer m_begin;
    QTimer m_count;
};

}  // namespace Portal
