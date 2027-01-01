// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>

#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <functional>

namespace Portal {

class InstanceItem;

// One world of the saves folder, with the backups that exist for it.
class WorldEntry : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString worldId READ worldId CONSTANT)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString folder READ folder CONSTANT)
    Q_PROPERTY(QUrl icon READ icon NOTIFY changed)
    Q_PROPERTY(QString gameMode READ gameMode NOTIFY changed)
    Q_PROPERTY(QString difficulty READ difficulty NOTIFY changed)
    Q_PROPERTY(bool cheats READ cheats NOTIFY changed)
    Q_PROPERTY(double size READ size NOTIFY changed)
    Q_PROPERTY(double lastPlayed READ lastPlayed NOTIFY changed)
    Q_PROPERTY(QVariantList backups READ backups NOTIFY changed)
    // As the game takes it when a world is made. Empty when it could not be read.
    Q_PROPERTY(QString seed READ seed NOTIFY changed)
    // The version that saved it last, and whether that is newer than the one this instance plays.
    Q_PROPERTY(QString version READ version NOTIFY changed)
    Q_PROPERTY(bool newer READ newer NOTIFY changed)
    // Days gone by in the world; -1 when it does not say.
    Q_PROPERTY(int days READ days NOTIFY changed)
    Q_PROPERTY(QString busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(double progress READ progress NOTIFY busyChanged)

   public:
    struct Facts {
        QString name;
        QUrl icon;
        QString gameMode = QStringLiteral("survival");
        QString difficulty = QStringLiteral("normal");
        bool cheats = false;
        double size = 0;
        double lastPlayed = 0;
        QVariantList backups;
        QString seed;
        QString version;
        // Every version of the game has a higher number than the one before; its names do not sort.
        int dataVersion = 0;
        bool newer = false;
        int days = -1;
    };

    WorldEntry(const QString& folder, QObject* parent) : QObject(parent), m_folder(folder) {}

    QString worldId() const { return m_folder; }
    QString folder() const { return m_folder; }
    QString name() const { return m_f.name; }
    QUrl icon() const { return m_f.icon; }
    QString gameMode() const { return m_f.gameMode; }
    QString difficulty() const { return m_f.difficulty; }
    bool cheats() const { return m_f.cheats; }
    double size() const { return m_f.size; }
    double lastPlayed() const { return m_f.lastPlayed; }
    QVariantList backups() const { return m_f.backups; }
    QString seed() const { return m_f.seed; }
    QString version() const { return m_f.version; }
    bool newer() const { return m_f.newer; }
    int days() const { return m_f.days; }
    QString busy() const { return m_busy; }
    // -1 while something runs: the launcher does not report how far a backup is.
    double progress() const { return m_busy.isEmpty() ? 0 : -1; }
    const Facts& facts() const { return m_f; }

    void assign(const Facts& facts);
    void setBusy(const QString& what);
    void setBackups(const QVariantList& backups);

   signals:
    void changed();
    void busyChanged();

   private:
    QString m_folder;
    Facts m_f;
    QString m_busy;
};

// The saves folder of one instance and its world backups. Reading worlds and
// copying them happens off the GUI thread; the backups are the launcher's own
// zips in <instance>/backups/worlds.
class InstanceWorlds : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(QVariantList all READ all NOTIFY allChanged)
    Q_PROPERTY(QVariantList removed READ removed NOTIFY allChanged)
    // A world is being brought in.
    Q_PROPERTY(bool importing READ importing NOTIFY importingChanged)

   public:
    explicit InstanceWorlds(QObject* parent = nullptr);
    ~InstanceWorlds() override;

    QObject* instance() const;
    void setInstance(QObject* instance);
    QVariantList all() const { return m_all; }
    QVariantList removed() const { return m_removed; }
    bool importing() const { return m_importing > 0; }

    Q_INVOKABLE void play(QObject* world);
    Q_INVOKABLE void backUp(QObject* world);
    Q_INVOKABLE void restore(QObject* world, const QString& backupId);
    Q_INVOKABLE void copyTo(QObject* world, QObject* target);
    Q_INVOKABLE void openFolder(QObject* world);
    // The name the game shows. The folder keeps its own, because backups, shortcuts and statistics go by it.
    Q_INVOKABLE void rename(QObject* world, const QString& name);
    // A second one beside it, to try something in.
    Q_INVOKABLE void duplicate(QObject* world, const QString& name);
    // A name for that which no world here has.
    Q_INVOKABLE QString copyName(QObject* world) const;
    // Asks where, and writes a .zip any launcher can import.
    Q_INVOKABLE void saveAs(QObject* world);
    Q_INVOKABLE void copySeed(QObject* world);
    // Where the player stood when this world was saved last, and what they had at hand. Comes as `recalled`:
    // { dimension, x, y, z, bed, death, held, bar, level }, the two places as { dimension, x, y, z }. Empty when it is not known.
    Q_INVOKABLE void recall(QObject* world);
    // Reads the worlds again, as after a change that no folder shows.
    Q_INVOKABLE void refresh() { m_timer.start(); }
    // Asks for a world with the system's own file dialog and brings it in.
    Q_INVOKABLE void importWorld();
    // Brings in worlds from files or folders, such as ones dropped on the page: a .zip that holds a
    // world, or a world folder. Each lands in the saves folder under a name that is free.
    Q_INVOKABLE void importFrom(const QVariantList& files);
    Q_INVOKABLE void remove(QObject* world);
    Q_INVOKABLE void restoreRemoved(QObject* world);

    // Names a backup file after why it was made, and reads the reason back.
    static QString reasonOf(const QString& fileName);
    static QString tagged(const QString& fileName, const QString& reason);
    // Backs up one world and says why in the file's name; such a backup is never pruned. Any thread. Returns what went wrong.
    static QString backUpAs(const QString& instanceRoot, const QString& worldDir, const QString& reason);
    // What is being done to a world goes with the world, not with the page that asked: leaving the instance and coming
    // back, or a second page, shows the same and starts nothing beside it. On the interface thread only.
    static void setBusy(const QString& saves, const QString& folder, const QString& what);
    static QString busyWith(const QString& saves, const QString& folder);
    // An error as a message can show it: every path in it shortened to its last part.
    static QString plainReason(const QString& error);

   signals:
    void instanceChanged();
    void allChanged();
    void importingChanged();
    void recalled(const QString& folder, const QVariantMap& left);
    // A world the page deleted is gone, and is in `removed` now: restoreRemoved can bring it back.
    void worldRemoved(QObject* world, const QString& name);
    // A world of the instance in `root` has another name now.
    void worldRenamed(const QString& root, const QString& folder, const QString& formerName);

   private:
    QString savesDir() const;
    QString rootDir() const;
    // Where the client jar of a version is kept, there or not.
    static QString clientJarOf(const QString& version);
    void reload();
    void apply(const QList<QPair<QString, WorldEntry::Facts>>& worlds, const QList<QPair<QString, WorldEntry::Facts>>& gone);
    bool isShared(const WorldEntry* world) const;
    WorldEntry* entryFor(QObject* object) const;
    // Every world folder the game could read, whether or not it was made by it.
    bool holds(const QString& folder) const;
    // Says so and answers true when the game, this launcher's or another's, has the world open.
    bool isOpen(const WorldEntry* world, const QString& why) const;
    void work(WorldEntry* world, const QString& what, const QString& failed, std::function<QString()> job, std::function<void()> after = {});

    QPointer<InstanceItem> m_item;
    // The version of the game the worlds were last held against.
    QString m_version;
    QVariantList m_all;
    QVariantList m_removed;
    QFileSystemWatcher m_watcher;
    QTimer m_timer;
    int m_generation = 0;
    int m_importing = 0;
    // Where a deleted world sits in the recycle bin this session.
    QHash<QString, QString> m_inBin;
    // Worlds that were just deleted here (folder and name), until the list has been read without them.
    QHash<QString, QString> m_deleted;
};

}  // namespace Portal
