// SPDX-License-Identifier: GPL-3.0-only
#include "SetAside.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QSet>

#include <utility>
namespace SetAside {

namespace {

QMutex g_lock;
QList<Kept> g_kept;
QSet<QString> g_done;

QString copyAside(const QString& path)
{
    QString target = path + QStringLiteral(".bad");
    for (int attempt = 0; QFile::exists(target); attempt++) {
        target = path + QLatin1Char('.') + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")) +
                 (attempt > 0 ? QLatin1Char('-') + QString::number(attempt) : QString()) + QStringLiteral(".bad");
    }
    return QFile::copy(path, target) ? target : QString();
}

}  // namespace

Notifier* notifier()
{
    static Notifier* one = [] {
        auto* made = new Notifier;
        // Lives as long as the program; parented so it goes with it.
        if (QCoreApplication::instance())
            made->setParent(QCoreApplication::instance());
        return made;
    }();
    return one;
}

QString keep(const QString& path, const QString& why)
{
    const QString key = QFileInfo(path).absoluteFilePath();
    QString copy;
    {
        QMutexLocker lock(&g_lock);
        // A file read twice in one run is kept once; the copy of its damaged state is already there.
        if (g_done.contains(key))
            return {};
        g_done.insert(key);
        copy = copyAside(path);
        g_kept.append({ .file = key, .copy = copy, .why = why });
    }
    qWarning().noquote() << "Settings file" << key << "could not be read whole (" << why << ")."
                         << (copy.isEmpty() ? QStringLiteral("No copy could be kept.") : QStringLiteral("A copy is kept as ") + copy);
    QMetaObject::invokeMethod(notifier(), &Notifier::kept, Qt::QueuedConnection);
    return copy;
}

void unopened(const QString& path, const QString& why)
{
    {
        QMutexLocker lock(&g_lock);
        g_kept.append({ .file = QFileInfo(path).absoluteFilePath(), .copy = {}, .why = why, .closed = true });
    }
    QMetaObject::invokeMethod(notifier(), &Notifier::kept, Qt::QueuedConnection);
}

QList<Kept> take()
{
    QMutexLocker lock(&g_lock);
    return std::exchange(g_kept, {});
}

}  // namespace SetAside
