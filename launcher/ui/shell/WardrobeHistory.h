// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "wardrobe/SkinHistory.h"

namespace Portal {

// The skins the Wardrobe's account has worn, for the page: one row per picture,
// newest first, with the words for when and where from already made. Each account
// has its own record; switching accounts reads the other one, off the GUI thread.
// Writing happens off it too, one write at a time, a moment after a change.
//
// Nothing here talks to the network. The candidates from this PC are only read.
class WardrobeHistory : public QAbstractListModel {
    Q_OBJECT
    // "none" (no account), "offline", "signedOut", "loading" or "ready".
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString accountName READ accountName NOTIFY stateChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // How many of them Portal saw worn, so have a date.
    Q_PROPERTY(int witnessed READ witnessed NOTIFY countChanged)
    Q_PROPERTY(QString wearingKey READ wearingKey NOTIFY countChanged)
    // Where a damaged record was moved to when it could not be read; empty normally.
    Q_PROPERTY(QString setAside READ setAside NOTIFY stateChanged)
    // Skins found on this PC that could go in: { key, name, where, file, slim, likely, inHistory }.
    Q_PROPERTY(QVariantList candidates READ candidates NOTIFY candidatesChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY candidatesChanged)
    // Files that looked like skins on this PC but could not be read as one.
    Q_PROPERTY(int unreadable READ unreadable NOTIFY candidatesChanged)

   public:
    enum Role {
        KeyRole = Qt::UserRole + 1,
        FileRole,
        SlimRole,
        CapeRole,
        LegacyRole,
        NameRole,
        TitleRole,
        DetailRole,
        WearingRole,
        DatedRole,
        SpellsRole,
        LastSeenRole,
        SourcesRole,
        GroupRole,
        ShelfRole,
        // The name Mojang's texture host gave it, where Portal ever saw one.
        TextureRole,
    };

    // What the scan of this PC gets from the Wardrobe: a skin it keeps, and whether an account brought it in.
    struct OwnSkin {
        QString path;
        QString name;
        bool slim = false;
        bool fromAccount = false;
        qint64 kept = 0;
    };

    explicit WardrobeHistory(const QString& root, QObject* parent = nullptr);
    ~WardrobeHistory() override;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString state() const { return m_state; }
    QString accountName() const { return m_accountName; }
    int count() const { return int(m_rows.size()); }
    int witnessed() const;
    QString wearingKey() const { return m_history.wearing(); }
    QString setAside() const { return m_history.setAsidePath(); }
    QVariantList candidates() const { return m_candidates; }
    bool scanning() const { return m_scanning; }
    int unreadable() const { return m_unreadable; }

    // The account the record is for. An empty profile id means there is none to keep.
    void setAccount(const QString& state, const QString& profileId, const QString& name);
    // Portal saw the account wearing this. Queued while the record is still being read.
    void sawWorn(const QByteArray& png, const QString& url, bool slim, const QString& capeId, const QString& how);
    // Which saved skins have which picture, so a row can say it is on the shelf already.
    void setShelf(const QHash<QString, QString>& skinByDigest);

    Q_INVOKABLE QVariant entry(const QString& key) const;
    Q_INVOKABLE int indexOfKey(const QString& key) const;
    Q_INVOKABLE QString keyAt(int row) const;
    Q_INVOKABLE void remove(const QString& key);
    // Empties the record. Returns a token for undo, 0 when there was nothing.
    Q_INVOKABLE int clearAll();
    Q_INVOKABLE void undo(int token);
    Q_INVOKABLE int addCandidates(const QStringList& keys);
    Q_INVOKABLE void dropCandidates();

    // Reads what this PC has. `roaming` is where other launchers keep their folders.
    void scan(const QString& roaming, const QString& ownFolder, const QList<OwnSkin>& own, bool oneAccount);
    // The picture of an entry, for keeping it as a saved skin.
    QByteArray picture(const QString& key) const;
    // Writes now, on this thread. For the end of the run.
    void flush();

#ifdef LAUNCHER_UI_DRIVER
    // Scripted runs: what the record holds and how it was last written.
    QVariantMap labState() const;
#endif

   signals:
    void stateChanged();
    void countChanged();
    void candidatesChanged();
    void removed(int token, int count);

   private:
    struct Found {
        QString key;
        QString name;
        QString kind;
        QString detail;
        QByteArray png;
        bool slim = false;
        bool likely = false;
        qint64 kept = 0;
    };
    void loaded(int serial, const Wardrobe::SkinHistory& history);
    void scanned(int serial, const QList<Found>& found, int unreadable);
    void changed();
    void sync();
    void scheduleSave();
    void writeNow();
    void setState(const QString& state);
    QString title(const Wardrobe::HistoryEntry& entry) const;
    QString detail(const Wardrobe::HistoryEntry& entry) const;
    QVariantList sources(const Wardrobe::HistoryEntry& entry) const;
    QString group(const Wardrobe::HistoryEntry& entry) const;
    QString tempDir();

    QString m_root;
    QString m_state = QStringLiteral("none");
    QString m_profile;
    QString m_accountName;
    Wardrobe::SkinHistory m_history;
    // What the view was last told, so a change is passed on as the rows that moved, came or went
    // and the list keeps its place under the pointer.
    QList<Wardrobe::HistoryEntry> m_rows;
    int m_loadSerial = 0;
    QList<std::function<void()>> m_waiting;  // sightings that came while the record was being read
    QTimer m_saveTimer;
    QThreadPool m_writer;  // one thread: writes land in the order they were made
    QHash<QString, QString> m_shelf;
    QHash<int, QList<Wardrobe::SkinHistory::Taken>> m_undo;
    int m_undoToken = 0;

    QVariantList m_candidates;
    QMultiHash<QString, Found> m_found;
    bool m_scanning = false;
    int m_scanSerial = 0;
    int m_unreadable = 0;
    QString m_temp;
    int m_writes = 0;
};

}  // namespace Portal
