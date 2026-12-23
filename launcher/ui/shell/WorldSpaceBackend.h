// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

#include "worldspace/WorldScan.h"

namespace Portal {

class InstanceItem;

// What takes up the space in one world, and the map of it. Made by the page that shows it and gone with it.
class WorldSpaceView : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY targetChanged)
    // The world's folder in saves/, and what the player calls it.
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY targetChanged)
    Q_PROPERTY(QString worldName READ worldName WRITE setWorldName NOTIFY targetChanged)

    // "none", "listing", "ready", "missing"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // A game has this world open: the map is the one from last time, and nothing is changed.
    Q_PROPERTY(bool open READ open NOTIFY changed)
    // A game runs, so the reading waits.
    Q_PROPERTY(bool waiting READ waiting NOTIFY progressed)
    Q_PROPERTY(bool mapping READ mapping NOTIFY progressed)
    Q_PROPERTY(double progress READ progress NOTIFY progressed)
    // The name the pictures go by, see WorldMapImages.
    Q_PROPERTY(QString map READ map NOTIFY changed)

    Q_PROPERTY(double bytes READ bytes NOTIFY changed)
    Q_PROPERTY(QString minecraft READ minecraft NOTIFY changed)
    // [{ index, id, name, bytes, land, regions, left, minX, minZ, maxX, maxZ, spawnX, spawnZ,
    //   player, playerX, playerZ }], in regions and blocks. `player`: this is where the owner stood when it was saved.
    Q_PROPERTY(QVariantList dimensions READ dimensions NOTIFY changed)
    // [{ kind, name, bytes }], the biggest first
    Q_PROPERTY(QVariantList kinds READ kinds NOTIFY changed)
    // What there is to say or do about it: [{ kind, title, detail, bytes, action, button }]
    Q_PROPERTY(QVariantList findings READ findings NOTIFY findingsChanged)
    // "bin" or "tighten" while something is done to this world, whichever page began it, and how far that is.
    Q_PROPERTY(QString busy READ busy NOTIFY findingsChanged)
    // What was just done about it, in a sentence.
    Q_PROPERTY(QString lately READ lately NOTIFY findingsChanged)
    Q_PROPERTY(double busyProgress READ busyProgress NOTIFY busyMoved)

   public:
    explicit WorldSpaceView(QObject* parent = nullptr);
    ~WorldSpaceView() override;

    static void registerTypes(const char* uri);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QString folder() const { return m_folder; }
    QString worldName() const { return m_name.isEmpty() ? m_folder : m_name; }
    void setWorldName(const QString& name);
    void setFolder(const QString& folder);

    QString state() const { return m_state; }
    bool open() const;
    bool waiting() const;
    bool mapping() const { return m_scan && m_scan->running(); }
    double progress() const;
    QString map() const { return m_map; }
    double bytes() const;
    QString minecraft() const;
    QVariantList dimensions() const { return m_dimensions; }
    QVariantList kinds() const { return m_kinds; }
    QVariantList findings() const { return m_findings; }
    QString busy() const;
    QString lately() const { return m_lately; }
    double busyProgress() const;

    // The chunk somebody was near for longest: { x, z, seconds, where }, or nothing.
    Q_INVOKABLE QVariantMap longest(int dimension) const;
    // The heaviest places of a dimension: [{ x, z, bytes, why }], in blocks.
    Q_INVOKABLE QVariantList heavy(int dimension) const;
    // The chunk at a block: { x, z, bytes, lived (seconds, -1 unknown), damaged }, or nothing.
    Q_INVOKABLE QVariantMap at(int dimension, double blockX, double blockZ) const;
    // The colours of a layer from little to much, for its legend.
    Q_INVOKABLE QStringList ramp(const QString& layer) const;
    // Reads the world again.
    Q_INVOKABLE void refresh();
    // Puts what a mod draws again by itself into the recycle bin.
    Q_INVOKABLE void farViewToBin();
    // Closes the gaps in the region files. Goes on when the page is closed, and stops for a game.
    Q_INVOKABLE void tighten();
    Q_INVOKABLE void openFolder();

   signals:
    void targetChanged();
    void changed();
    void progressed();
    void findingsChanged();
    void busyMoved();
    void regionReady(int dimension, int x, int z);

   private:
    QString worldPath() const;
    void begin();
    void takeList();
    void find();
    // Where a block of this dimension is, for a person: from spawn where that means something.
    QString whereIs(int dimension, int x, int z) const;

    QPointer<InstanceItem> m_item;
    QString m_folder;
    QString m_name;
    QString m_state = QStringLiteral("none");
    QString m_map;
    QString m_lately;
    QString m_binning;  // the world whose far view goes to the bin
    std::unique_ptr<WorldSpace::WorldScan> m_scan;
    QVariantList m_dimensions;
    QVariantList m_kinds;
    QVariantList m_findings;
    QTimer m_begin;
    QTimer m_tell;
};

}  // namespace Portal
