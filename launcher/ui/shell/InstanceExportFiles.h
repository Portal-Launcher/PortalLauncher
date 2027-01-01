// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <optional>
#include <QAbstractListModel>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <atomic>
#include <functional>
#include <memory>

#include "archive/ExportTree.h"

class BaseInstance;

namespace Portal {

// The files of an export as rows a person can open and tick: one row for each file or folder that is
// in sight. Looking through the folder happens on a worker; `ready` says when it is done.
class InstanceExportFiles : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    Q_PROPERTY(int count READ count NOTIFY readyChanged)
    // In words: "1.2 GB", of everything and of what is ticked.
    Q_PROPERTY(QString totalSize READ totalSize NOTIFY choiceChanged)
    Q_PROPERTY(QString chosenSize READ chosenSize NOTIFY choiceChanged)
    Q_PROPERTY(int leftOutCount READ leftOutCount NOTIFY choiceChanged)
    // { worlds, screenshots, settings, backups, players, looks }: "none", "some" or "all"; a kind this instance has none of is missing.
    Q_PROPERTY(QVariantMap groups READ groups NOTIFY choiceChanged)

   public:
    enum Roles { NameRole = Qt::UserRole + 1, PathRole, DepthRole, FolderRole, OpenRole, SizeRole, StateRole, LockedRole };

    explicit InstanceExportFiles(QObject* parent = nullptr) : QAbstractListModel(parent) {}
    ~InstanceExportFiles() override;

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(m_rows.size()); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool ready() const { return m_ready; }
    int count() const { return static_cast<int>(m_rows.size()); }
    QString totalSize() const;
    QString chosenSize() const;
    int leftOutCount() const;
    QVariantMap groups() const;

    // What a zip carries in place of the files of the same name: always an instance.cfg with only the settings that
    // travel (no commands, Java paths or accounts), and the play time in a file of its own when it is kept.
    // Nothing when the instance.cfg cannot be made: the export has to stop then, never carry the file as it is.
    static std::optional<QHash<QString, QByteArray>> statsFiles(BaseInstance* instance, bool keep);

    // gamePrefix: the game folder below root, empty when root is it.
    void look(const QString& root, const QString& gamePrefix, const std::function<bool(const QString&)>& excluded, const QSet<QString>& locked);
    void forget();
    // The mods a server has no use for, as they lie in the mods folder: the group "players".
    void setPlayerMods(const QStringList& files);
    QStringList leftOut() const { return m_tree.leftOut(); }
    // For look() and for tests.
    void setTree(const ExportTree& tree);

    Q_INVOKABLE void toggle(int row);
    Q_INVOKABLE void setOpen(int row, bool open);
    // Ticks or unticks one of the groups. Remembered when the files are not known yet.
    Q_INVOKABLE void setGroup(const QString& group, bool on);

   signals:
    void readyChanged();
    void choiceChanged();

   private:
    QList<int> groupNodes(const QString& group) const;
    int depthOf(int node) const;
    void changed();

    ExportTree m_tree;
    QList<int> m_rows;
    QSet<int> m_open;
    QString m_gamePrefix;
    QStringList m_playerMods;
    QMap<QString, bool> m_waiting;
    bool m_ready = false;
    int m_generation = 0;
    std::shared_ptr<std::atomic_bool> m_cancel;
};

}  // namespace Portal
