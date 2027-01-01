// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceExportFiles.h"
#include "InstanceCfgRules.h"
#include "palette/ExportRules.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QPointer>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>

#include "BaseInstance.h"
#include "PlayStats.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

QString sizeWords(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

}  // namespace

InstanceExportFiles::~InstanceExportFiles()
{
    if (m_cancel)
        m_cancel->store(true);
}

std::optional<QHash<QString, QByteArray>> InstanceExportFiles::statsFiles(BaseInstance* instance, bool keep)
{
    QHash<QString, QByteArray> out;
    if (keep) {
        PlayStats stats;
        stats.totalSeconds = instance->settings()->get("totalTimePlayed").toLongLong();
        stats.lastSeconds = instance->settings()->get("lastTimePlayed").toLongLong();
        stats.lastLaunch = instance->lastLaunch();
        stats.origin = instance->settings()->get("LifetimeOrigin").toString();
        stats.undated = std::max<qint64>(0, instance->settings()->get("LifetimeUndated").toLongLong());
        stats.owner = instance->settings()->get("LifetimeOwner").toString();
        if (!stats.isEmpty())
            out.insert(PlayStats::FileName, stats.toJson());
    }
    const QString name = QStringLiteral("instance.cfg");
    QFile file(QDir(instance->instanceRoot()).filePath(name));
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    // Only the keys that describe the game travel; commands, Java paths and the like never leave this PC.
    // The play time is in its own file or not sent at all, so it is never in this one.
    const std::optional<QByteArray> safe = InstanceCfgRules::forExport(PlayStats::without(file.readAll()));
    if (!safe)
        return std::nullopt;
    out.insert(name, *safe);
    return out;
}

QVariant InstanceExportFiles::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const int node = m_rows.at(index.row());
    const ExportTree::Node& it = m_tree.at(node);
    switch (role) {
        case NameRole:
            return it.name;
        case PathRole:
            return m_tree.path(node);
        case DepthRole:
            return depthOf(node);
        case FolderRole:
            return it.folder;
        case OpenRole:
            return m_open.contains(node);
        case SizeRole:
            return sizeWords(it.bytes);
        case StateRole: {
            const ExportTree::State state = m_tree.state(node);
            return static_cast<int>(state == ExportTree::State::All    ? Qt::Checked
                                    : state == ExportTree::State::None ? Qt::Unchecked
                                                                       : Qt::PartiallyChecked);
        }
        case LockedRole:
            return it.locked;
        default:
            return {};
    }
}

QHash<int, QByteArray> InstanceExportFiles::roleNames() const
{
    return { { NameRole, "name" }, { PathRole, "path" }, { DepthRole, "depth" }, { FolderRole, "folder" },
             { OpenRole, "open" }, { SizeRole, "size" }, { StateRole, "ticked" }, { LockedRole, "locked" } };
}

int InstanceExportFiles::depthOf(int node) const
{
    int depth = 0;
    for (int at = m_tree.at(node).parent; at > 0; at = m_tree.at(at).parent)
        depth++;
    return depth;
}

QString InstanceExportFiles::totalSize() const
{
    return m_tree.isEmpty() ? QString() : sizeWords(m_tree.at(0).bytes);
}

QString InstanceExportFiles::chosenSize() const
{
    return m_tree.isEmpty() ? QString() : sizeWords(m_tree.at(0).chosenBytes);
}

int InstanceExportFiles::leftOutCount() const
{
    return m_tree.isEmpty() ? 0 : m_tree.at(0).files - m_tree.at(0).chosenFiles;
}

QList<int> InstanceExportFiles::groupNodes(const QString& group) const
{
    QStringList paths;
    const QString game = m_gamePrefix.isEmpty() ? QString() : m_gamePrefix + QLatin1Char('/');
    if (group == QLatin1String("worlds"))
        // Mods that back worlds up do it into the game folder.
        paths = { game + QStringLiteral("saves"), game + QStringLiteral("backups") };
    else if (group == QLatin1String("backups") && !m_gamePrefix.isEmpty())
        // The launcher's own are beside it.
        paths = { QStringLiteral("backups") };
    else if (group == QLatin1String("screenshots"))
        paths = { game + QStringLiteral("screenshots") };
    else if (group == QLatin1String("looks"))
        paths = { game + QStringLiteral("resourcepacks"), game + QStringLiteral("shaderpacks") };
    else if (group == QLatin1String("players")) {
        for (const QString& file : m_playerMods)
            paths.append(game + QStringLiteral("mods/") + file);
    } else if (group == QLatin1String("settings") && !m_tree.isEmpty()) {
        if (const int folder = m_gamePrefix.isEmpty() ? 0 : m_tree.find(m_gamePrefix); folder >= 0) {
            for (const int node : m_tree.at(folder).children) {
                if (!m_tree.at(node).folder && Export::isSettings(m_tree.at(node).name))
                    paths.append(game + m_tree.at(node).name);
            }
        }
    }
    paths.removeDuplicates();
    QList<int> out;
    for (const QString& path : std::as_const(paths)) {
        if (const int node = m_tree.find(path); node > 0)
            out.append(node);
    }
    return out;
}

QVariantMap InstanceExportFiles::groups() const
{
    QVariantMap out;
    for (const QString& group : { QStringLiteral("worlds"), QStringLiteral("screenshots"), QStringLiteral("settings"),
                                  QStringLiteral("backups"), QStringLiteral("players"), QStringLiteral("looks") }) {
        int files = 0;
        int chosen = 0;
        for (const int node : groupNodes(group)) {
            files += m_tree.at(node).files;
            chosen += m_tree.at(node).chosenFiles;
        }
        if (files > 0)
            out.insert(group, chosen == 0 ? QStringLiteral("none") : chosen == files ? QStringLiteral("all") : QStringLiteral("some"));
    }
    return out;
}

void InstanceExportFiles::setPlayerMods(const QStringList& files)
{
    m_playerMods = files;
    emit choiceChanged();
}

void InstanceExportFiles::forget()
{
    if (m_cancel)
        m_cancel->store(true);
    m_cancel.reset();
    ++m_generation;
    m_waiting.clear();
    beginResetModel();
    m_tree = {};
    m_rows.clear();
    m_open.clear();
    endResetModel();
    m_ready = false;
    emit readyChanged();
    emit choiceChanged();
}

void InstanceExportFiles::look(const QString& root, const QString& gamePrefix, const std::function<bool(const QString&)>& excluded,
                               const QSet<QString>& locked)
{
    forget();
    m_gamePrefix = gamePrefix;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    const int generation = m_generation;
    QPointer<InstanceExportFiles> self(this);
    (void)QtConcurrent::run([self, root, excluded, locked, generation, cancel = m_cancel] {
        const ExportTree tree = ExportTree::scan(root, excluded, locked, cancel.get());
        QMetaObject::invokeMethod(
            qApp,
            [self, tree, generation] {
                if (self && generation == self->m_generation)
                    self->setTree(tree);
            },
            Qt::QueuedConnection);
    });
}

void InstanceExportFiles::setTree(const ExportTree& tree)
{
    beginResetModel();
    m_tree = tree;
    m_open.clear();
    m_rows = tree.isEmpty() ? QList<int>() : tree.at(0).children;
    for (auto it = m_waiting.begin(); it != m_waiting.end(); ++it) {
        for (const int node : groupNodes(it.key()))
            m_tree.choose(node, it.value());
    }
    m_waiting.clear();
    endResetModel();
    m_ready = true;
    emit readyChanged();
    emit choiceChanged();
}

void InstanceExportFiles::changed()
{
    if (!m_rows.isEmpty())
        emit dataChanged(index(0), index(static_cast<int>(m_rows.size()) - 1), { StateRole });
    emit choiceChanged();
}

void InstanceExportFiles::toggle(int row)
{
    if (row < 0 || row >= m_rows.size() || m_tree.at(m_rows.at(row)).locked)
        return;
    const int node = m_rows.at(row);
    // A folder that is partly in goes in whole first.
    const bool on = m_tree.state(node) != ExportTree::State::All;
    m_tree.choose(node, on);
    changed();
}

void InstanceExportFiles::setGroup(const QString& group, bool on)
{
    if (!m_ready) {
        m_waiting.insert(group, on);
        return;
    }
    for (const int node : groupNodes(group))
        m_tree.choose(node, on);
    changed();
}

void InstanceExportFiles::setOpen(int row, bool open)
{
    if (row < 0 || row >= m_rows.size())
        return;
    const int node = m_rows.at(row);
    if (!m_tree.at(node).folder || m_open.contains(node) == open)
        return;
    if (open) {
        const QList<int>& children = m_tree.at(node).children;
        m_open.insert(node);
        if (!children.isEmpty()) {
            beginInsertRows({}, row + 1, row + static_cast<int>(children.size()));
            for (int i = 0; i < children.size(); i++)
                m_rows.insert(row + 1 + i, children.at(i));
            endInsertRows();
        }
    } else {
        // Everything below it goes, also what is open further down.
        const int depth = depthOf(node);
        int last = row;
        while (last + 1 < m_rows.size() && depthOf(m_rows.at(last + 1)) > depth)
            m_open.remove(m_rows.at(++last));
        m_open.remove(node);
        if (last > row) {
            beginRemoveRows({}, row + 1, last);
            m_rows.remove(row + 1, last - row);
            endRemoveRows();
        }
    }
    emit dataChanged(index(row), index(row), { OpenRole });
}

}  // namespace Portal
