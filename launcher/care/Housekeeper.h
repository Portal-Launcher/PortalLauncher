// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QLockFile>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>

#include <memory>

#include "KeptFile.h"
#include "care/GameLedger.h"
#include "care/TidyFiles.h"
#include "diskpress/Smaller.h"

class InstanceList;
class MinecraftInstance;

namespace Care {

// Tidies up behind the games by itself: old downloads and pictures, and Minecraft versions, libraries, sounds and Java
// that no instance has needed for two weeks. What it removes is something Portal fetched and can fetch again, still
// exactly as it was fetched, or a world backup that was cut off while it was written and that nothing can open. It never runs beside a game, a download or a second Portal, and stops at once when one
// starts. What it did is kept and shown in Settings, Storage.
class Housekeeper : public QObject {
    Q_OBJECT

   public:
    explicit Housekeeper(InstanceList* instances, QObject* parent = nullptr);
    ~Housekeeper() override;

    // The player deleted this instance in Portal, so it needs nothing any more. Any thread.
    static void forget(const QString& instanceRoot);
    // What this instance is made of was fetched for a moment only and nobody keeps it: its days start now. Window's thread.
    static void borrowed(MinecraftInstance* instance);

    void start(int delayMs);

    // For the settings page: on, running, offline (it waits for a connection), last { at, bytes, what }, history, next [{ name, days, bytes }], why (what keeps it
    // from judging the game files), away (instances it remembers that are not here).
    QVariantMap about() const;
    void setOn(bool on);
    // Whether nothing else is going on that uses these files.
    bool free() const { return !m_running && quiet() && alone(); }

    // Everything there is to keep small, for another thread.
    static DiskPress::Places everything(InstanceList* instances);

   signals:
    void changed();
    // Something was removed.
    void cleaned();

   private:
    struct Place {
        QString root;
        QString id;
        QString name;
        QString java;
        QString stamp;
    };
    struct Look {
        QList<Place> places;
        QStringList chosen;
        QString why;  // set when not every instance could be looked at
        QList<GameLedger::Thing> java;
        qsizetype next = 0;
    };
    struct Result {
        Freed downloads;
        Freed games;
        Freed backups;
        Freed smaller;
        QStringList names;
        QStringList gone;
        QStringList notOurs;
    };

    bool on() const;
    // Nothing else is going on that uses these files or the disk.
    bool quiet() const;
    bool alone() const;
    void pause();
    void look();
    void resolveSome();
    bool resolve(const Place& place);
    // Needs and Java versions, or false while not all of it is known.
    bool needsOf(MinecraftInstance* instance, Home& home) const;
    void judge();
    void tidy();
    void done(const Result& result);
    void load();
    void save();
    QString dataRoot() const;

    QPointer<InstanceList> m_instances;
    QThreadPool m_pool;
    QTimer m_timer;
    QTimer m_save;
    KeptFile m_file;
    GameLedger m_ledger;
    bool m_loaded = false;
    bool m_running = false;
    Look m_look;
    QString m_why;
    bool m_waits = false;
    QStringList m_away;
    qint64 m_lookedAt = 0;
    QVariantList m_history;  // newest first: { at, bytes, downloads, names }
    std::shared_ptr<Gate> m_gate;
    std::unique_ptr<QLockFile> m_open;
};

}  // namespace Care
