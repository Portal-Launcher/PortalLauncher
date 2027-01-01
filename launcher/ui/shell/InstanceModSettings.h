// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QVariantList>

#include <atomic>
#include <memory>

#include "modconfig/ModSettings.h"

namespace Portal {

class InstanceItem;

// The values of one mod's files, or of every mod's when something is searched for.
class ModSettingRows : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

   public:
    enum Roles { FileRole = Qt::UserRole + 1, KeyRole, TitleRole, GroupRole, KindRole, TextRole, FromRole, ToRole, ChoicesRole, NoteRole, ChangedRole, OriginalRole };

    explicit ModSettingRows(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(m_shown.size()); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return static_cast<int>(m_shown.size()); }

    // A place in the list: a value, or with -1 a file that can only be opened.
    struct Row {
        int file = 0;
        int value = -1;
        bool operator==(const Row&) const = default;
    };
    // `withOwner`: the headings say whose the values are too.
    void show(const QList<ModConfig::Settings>* all, const QList<Row>& rows, bool withOwner);
    void fileChanged(int file);
    void clear();

   signals:
    void countChanged();

   private:
    QString heading(const Row& row) const;

    const QList<ModConfig::Settings>* m_all = nullptr;
    QList<Row> m_shown;
    bool m_withOwner = false;
};

// The settings of an instance's mods, out of the files in its config folders, for the page that changes them. Everything is
// read and written off the interface thread; a change is in the file at once, and the first one of a file leaves a copy of it
// in the instance's backups folder. Nothing is written while the game runs, because many mods write theirs when it closes.
class InstanceModSettings : public QObject {
    Q_OBJECT
    // "" before anything was read, "reading", "ready" or "none" (no mod has written one yet).
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool locked READ locked NOTIFY lockedChanged)
    // [{ id, name }], by name.
    Q_PROPERTY(QVariantList owners READ owners NOTIFY ownersChanged)
    Q_PROPERTY(QString owner READ owner WRITE setOwner NOTIFY ownerChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(bool onlyChanged READ onlyChanged WRITE setOnlyChanged NOTIFY onlyChangedChanged)
    // How many values are not what they came as.
    Q_PROPERTY(int changed READ changed NOTIFY tallied)
    Q_PROPERTY(QObject* rows READ rows CONSTANT)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY canUndoChanged)
    // More answers to the search than are shown.
    Q_PROPERTY(bool cut READ cut NOTIFY cutChanged)

   public:
    explicit InstanceModSettings(QObject* parent = nullptr);
    ~InstanceModSettings() override;

    void setInstance(InstanceItem* item);
    QString state() const { return m_state; }
    bool locked() const;
    QVariantList owners() const { return m_owners; }
    QString owner() const { return m_owner; }
    void setOwner(const QString& owner);
    QString query() const { return m_query; }
    void setQuery(const QString& query);
    bool onlyChanged() const { return m_onlyChanged; }
    void setOnlyChanged(bool on);
    int changed() const { return m_changed; }
    QObject* rows() const { return m_rows; }
    bool canUndo() const { return !m_done.isEmpty() && !m_writing && !locked(); }
    bool cut() const { return m_cut; }

    // Reads everything again. With the id of a mod, its settings are the ones shown afterwards.
    Q_INVOKABLE void open(const QString& modId = {});
    Q_INVOKABLE void close();
    // Whether the config folder has something by the name of this mod. Looks at names only.
    Q_INVOKABLE bool hasSettings(const QString& modId, const QString& name) const;
    // Returns what is wrong with the value, or nothing when it is on its way into the file.
    Q_INVOKABLE QString set(int file, const QString& key, const QString& input);
    // Back to what the pack or the mod had.
    Q_INVOKABLE QString reset(int file, const QString& key);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void openFile(int file);
    Q_INVOKABLE int changedIn(const QString& owner) const { return m_changedIn.value(owner); }

   signals:
    void stateChanged();
    void lockedChanged();
    void ownersChanged();
    void tallied();
    void ownerChanged();
    void queryChanged();
    void onlyChangedChanged();
    void canUndoChanged();
    void cutChanged();
    // A change did not get into its file, or was taken back.
    void failed(const QString& problem);

   private:
    struct Write {
        QString file;
        QString key;
        QString input;
    };
    struct Done {
        QString file;
        ModConfig::Saved saved;
    };

    void setState(const QString& state);
    void tally();
    void refresh();
    void writeNext();
    void wrote(const QString& file, const ModConfig::Saved& saved);
    int fileAt(const QString& path) const;

    QPointer<InstanceItem> m_item;
    ModSettingRows* m_rows;
    QList<ModConfig::Settings> m_all;
    QString m_state;
    QVariantList m_owners;
    QString m_owner;
    QString m_query;
    bool m_onlyChanged = false;
    int m_changed = 0;
    QHash<QString, int> m_changedIn;
    bool m_cut = false;
    bool m_wasLocked = false;
    bool m_open = false;
    // The answer of an earlier reading, or for another instance, is not wanted any more.
    std::shared_ptr<std::atomic_bool> m_stop;
    QList<Write> m_waiting;
    bool m_writing = false;
    QSet<QString> m_copied;
    QList<Done> m_done;
};

}  // namespace Portal
