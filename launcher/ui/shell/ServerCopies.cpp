// SPDX-License-Identifier: GPL-3.0-only
#include "ServerCopies.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <QtConcurrentRun>

#include <algorithm>

#include "InstanceItem.h"
#include "PrivateServers.h"
#include "ShellLibrary.h"
#include "ShellNotice.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/ServersDat.h"

namespace Portal {

ServerCopies::ServerCopies(Library* library) : QObject(library), m_library(library)
{
    // A moment after a game has closed, when its own list is written.
    connect(library, &Library::runningChanged, this, [this] {
        if (!m_waiting.isEmpty())
            QTimer::singleShot(2000, this, &ServerCopies::lookAtWaiting);
    });
    // What the last session did not get to, once it is known which instances there are.
    for (const PrivateServers::Store::Waiting& one : PrivateServers::Store::get().waiting())
        m_waiting.append({ one.instance, one.address });
    if (!m_waiting.isEmpty()) {
        connect(library, &Library::loadedChanged, this, &ServerCopies::lookAtWaiting);
        QTimer::singleShot(0, this, &ServerCopies::lookAtWaiting);
    }
}

ServerCopies* ServerCopies::of(Library* library)
{
    if (auto* there = library->findChild<ServerCopies*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new ServerCopies(library);
}

ServerCopies::List ServerCopies::listOf(const InstanceItem* item)
{
    const MinecraftInstance* instance = item->instance();
    if (!instance)
        return {};
    return { item->instanceId(), item->name(), QDir(instance->gameRoot()).filePath(QStringLiteral("servers.dat")),
             QDir(instance->instanceRoot()).filePath(QStringLiteral("backups/servers")) };
}

bool ServerCopies::busy(const InstanceItem* item)
{
    return item->running() || item->launching();
}

void ServerCopies::find(const QString& address, const QString& exceptId, QObject* context, const std::function<void(const QVariantList&)>& found)
{
    QList<List> lists;
    QString own;
    for (const InstanceItem* item : m_library->instances()) {
        const List list = listOf(item);
        if (item->instanceId() == exceptId)
            own = list.file;
        else if (!list.file.isEmpty())
            lists.append(list);
    }
    const QPointer<ServerCopies> self(this);
    const QPointer<QObject> asking(context);
    (void)QtConcurrent::run([self, asking, found, lists, own, wanted = PrivateServers::key(address)] {
        QStringList ids;
        // Instances can share one game folder; its list is one list.
        QSet<QString> seen{ QFileInfo(own).canonicalFilePath() };
        for (const List& list : lists) {
            const QString real = QFileInfo(list.file).canonicalFilePath();
            if (real.isEmpty() || seen.contains(real))
                continue;
            seen.insert(real);
            const QList<ServersDat::Entry> entries = ServersDat::read(list.file);
            if (std::any_of(entries.cbegin(), entries.cend(),
                            [&wanted](const ServersDat::Entry& entry) { return PrivateServers::key(entry.address) == wanted; }))
                ids.append(list.id);
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, asking, found, ids] {
                if (!self || !asking)
                    return;
                QVariantList out;
                for (const QString& id : ids) {
                    if (const InstanceItem* item = self->m_library->itemFor(id))
                        out.append(QVariantMap{ { "id", id }, { "name", item->name() }, { "running", busy(item) } });
                }
                found(out);
            },
            Qt::QueuedConnection);
    });
}

void ServerCopies::takeOut(const QString& address, const QStringList& instanceIds)
{
    QList<List> now;
    QStringList later;
    for (const QString& id : instanceIds) {
        const InstanceItem* item = m_library->itemFor(id);
        if (!item || !item->instance())
            continue;
        if (busy(item)) {
            m_waiting.append({ id, address });
            later.append(item->name());
        } else {
            now.append(listOf(item));
        }
    }
    if (!later.isEmpty()) {
        keepWaiting();
        say(QStringLiteral("info"), tr("%1: after the game is closed").arg(later.join(QStringLiteral(", "))),
            tr("The game keeps its own server list while it runs. The server is taken out when it has closed."));
    }
    if (!now.isEmpty())
        takeOutNow(address, now);
}

void ServerCopies::takeOutNow(const QString& address, const QList<List>& lists)
{
    const QPointer<ServerCopies> self(this);
    (void)QtConcurrent::run([self, address, lists] {
        int changed = 0;
        QStringList failed;
        QStringList done;
        QString why;
        for (const List& list : lists) {
            QString problem;
            const int gone = PrivateServers::takeOut(list.file, address, list.backups, &problem);
            if (gone > 0)
                changed++;
            else if (gone < 0) {
                failed.append(list.name);
                why = problem;
            }
            if (gone >= 0)
                done.append(list.id);
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, address, changed, failed, done, why] {
                if (!self)
                    return;
                self->m_waiting.removeIf([&](const Waiting& one) {
                    return done.contains(one.id) && PrivateServers::key(one.address) == PrivateServers::key(address);
                });
                self->keepWaiting();
                if (changed > 0)
                    say(QStringLiteral("success"), tr("Taken out of %n server list(s)", nullptr, changed),
                        tr("Each list as it was is in the backups folder of its instance."));
                if (!failed.isEmpty())
                    say(QStringLiteral("warning"), tr("The server list of %1 is unchanged").arg(failed.join(QStringLiteral(", "))), why);
            },
            Qt::QueuedConnection);
    });
}

void ServerCopies::lookAtWaiting()
{
    if (!m_library->loaded())
        return;
    QList<Waiting> still;
    QHash<QString, QList<List>> ready;
    for (Waiting one : std::as_const(m_waiting)) {
        const InstanceItem* item = m_library->itemFor(one.id);
        // Not any more when the instance is gone or the server is no longer kept private.
        if (!item || !item->instance() || !PrivateServers::contains(one.address))
            continue;
        if (!busy(item) && !one.tried) {
            one.tried = true;
            ready[one.address].append(listOf(item));
        }
        still.append(one);
    }
    m_waiting = still;
    keepWaiting();
    for (auto it = ready.cbegin(); it != ready.cend(); ++it)
        takeOutNow(it.key(), it.value());
}

void ServerCopies::keepWaiting()
{
    QList<PrivateServers::Store::Waiting> all;
    for (const Waiting& one : std::as_const(m_waiting))
        all.append({ one.id, one.address });
    PrivateServers::Store::get().setWaiting(all);
}

}  // namespace Portal
