// SPDX-License-Identifier: GPL-3.0-only
#include "SetAside.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QSet>

#include <utility>
namespace SetAside {

namespace {

QMutex g_lock;
QList<Kept> g_kept;
struct Done {
    qint64 size = 0;
    QDateTime changed;
    QString copy;
};
QHash<QString, Done> g_done;
QSet<QString> g_told;

// With the lock held. Each file is told about once: a store that asks again and again is not a new event.
void tell(const QString& key, const QString& copy, const QString& why, Kept::What what)
{
    const QString about = QString::number(static_cast<int>(what)) + key;
    if (g_told.contains(about))
        return;
    g_told.insert(about);
    g_kept.append({ key, copy, what, why });
    QMetaObject::invokeMethod(notifier(), &Notifier::kept, Qt::QueuedConnection);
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

QString freeName(const QString& path)
{
    QString target = path + QStringLiteral(".bad");
    for (int attempt = 0; QFile::exists(target); attempt++) {
        target = path + QLatin1Char('.') + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")) +
                 (attempt > 0 ? QLatin1Char('-') + QString::number(attempt) : QString()) + QStringLiteral(".bad");
    }
    return target;
}

bool keep(const QString& path, const QString& why, QString* copy)
{
    const QFileInfo info(path);
    const QString key = info.absoluteFilePath();
    QMutexLocker lock(&g_lock);
    // A file read twice in one run is kept once; the copy of its damaged state is already there.
    if (const auto done = g_done.constFind(key); done != g_done.constEnd() && done->size == info.size() && done->changed == info.lastModified()) {
        if (copy)
            *copy = done->copy;
        return true;
    }
    const QString target = freeName(path);
    const bool copied = QFile::copy(path, target);
    if (copied) {
        g_done.insert(key, { info.size(), info.lastModified(), target });
        if (copy)
            *copy = target;
    }
    qWarning().noquote() << key << "could not be read whole (" << why << ")."
                         << (copied ? QStringLiteral("A copy is kept as ") + target : QStringLiteral("No copy could be kept."));
    if (!why.isEmpty())
        tell(key, copied ? target : QString(), why, Kept::What::Damaged);
    return copied;
}

bool moveAside(const QString& path, const QString& why, QString* copy)
{
    const QString key = QFileInfo(path).absoluteFilePath();
    QMutexLocker lock(&g_lock);
    const QString target = freeName(path);
    if (!QFile::rename(path, target))
        return false;
    qWarning().noquote() << key << "is kept as" << target << "(" << why << ")";
    if (copy)
        *copy = target;
    if (!why.isEmpty())
        tell(key, target, why, Kept::What::Damaged);
    return true;
}

void waiting(const QString& path, const QString& why)
{
    QMutexLocker lock(&g_lock);
    tell(QFileInfo(path).absoluteFilePath(), QString(), why, Kept::What::Unreadable);
}

void newer(const QString& path, const QString& why)
{
    QMutexLocker lock(&g_lock);
    tell(QFileInfo(path).absoluteFilePath(), QString(), why, Kept::What::Newer);
}

void notSaved(const QString& path)
{
    const QString why = QCoreApplication::translate(
        "SetAside", "Another program may have it open, or the disk is full. Portal keeps trying, and your changes wait until then.");
    QMutexLocker lock(&g_lock);
    tell(QFileInfo(path).absoluteFilePath(), QString(), why, Kept::What::NotSaved);
}

QList<Kept> take()
{
    QMutexLocker lock(&g_lock);
    return std::exchange(g_kept, {});
}

}  // namespace SetAside
