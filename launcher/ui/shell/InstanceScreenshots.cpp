// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceScreenshots.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QRegularExpression>
#include <QtConcurrentRun>

#include "BaseInstance.h"
#include "ContentImageProvider.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "ShellLibrary.h"
#include "ShellBin.h"
#include "ShellNotice.h"

namespace Portal {

namespace {

struct Shot {
    QString path;
    QString name;
    QString world;
    double taken = 0;
    int width = 0;
    int height = 0;
};

// Runs on a worker thread. Only the file headers are read, never the pictures.
QList<Shot> scan(const QString& root, QStringList* folders)
{
    QList<Shot> out;
    QDirIterator it(root, { QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg") }, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo info = it.fileInfo();
        Shot shot;
        shot.path = info.absoluteFilePath();
        shot.name = info.fileName();
        shot.taken = InstanceScreenshots::takenFromName(shot.name, static_cast<double>(info.lastModified().toMSecsSinceEpoch()));
        // Newer versions of the game keep a world's pictures in a folder of its own.
        const QString relative = QDir(root).relativeFilePath(info.absolutePath());
        const QStringList parts = relative.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (parts.size() >= 2 && parts.first() == QLatin1String("worlds"))
            shot.world = parts.at(1);
        else if (parts.size() == 1 && parts.first() != QLatin1String("."))
            shot.world = parts.first();
        const QSize size = QImageReader(shot.path).size();
        shot.width = size.width();
        shot.height = size.height();
        out.append(shot);
    }
    std::stable_sort(out.begin(), out.end(), [](const Shot& a, const Shot& b) { return a.taken > b.taken; });
    if (folders) {
        QDirIterator dirs(root, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (dirs.hasNext())
            folders->append(dirs.next());
    }
    return out;
}

QString pathOf(const QVariant& shot)
{
    return QUrl(shot.toMap().value(QStringLiteral("file")).toString()).toLocalFile();
}

}  // namespace

InstanceScreenshots::InstanceScreenshots(QObject* parent) : QObject(parent), m_watcher(this)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(600);
    connect(&m_timer, &QTimer::timeout, this, &InstanceScreenshots::reload);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_timer.start(); });
}

QObject* InstanceScreenshots::instance() const
{
    return m_item;
}

QString InstanceScreenshots::folder() const
{
    return m_item && m_item->instance() ? FS::PathCombine(m_item->instance()->gameRoot(), "screenshots") : QString();
}

double InstanceScreenshots::takenFromName(const QString& fileName, double fallback)
{
    static const QRegularExpression stamp(QStringLiteral("^(\\d{4})-(\\d{2})-(\\d{2})_(\\d{2})\\.(\\d{2})\\.(\\d{2})"));
    const auto match = stamp.match(fileName);
    if (!match.hasMatch())
        return fallback;
    const QDateTime when(QDate(match.captured(1).toInt(), match.captured(2).toInt(), match.captured(3).toInt()),
                         QTime(match.captured(4).toInt(), match.captured(5).toInt(), match.captured(6).toInt()));
    return when.isValid() ? static_cast<double>(when.toMSecsSinceEpoch()) : fallback;
}

void InstanceScreenshots::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    m_item = item;
    m_all.clear();
    emit instanceChanged();
    emit allChanged();
    if (!m_item)
        return;
    // A session usually leaves new pictures behind.
    connect(m_item, &InstanceItem::activityChanged, this, [this] {
        if (m_item && !m_item->running() && !m_item->launching())
            m_timer.start();
    });
    reload();
}

void InstanceScreenshots::reload()
{
    if (!m_item)
        return;
    const int generation = ++m_generation;
    const QString root = folder();
    QPointer<InstanceScreenshots> self(this);
    (void)QtConcurrent::run([self, root, generation] {
        QStringList folders;
        const QList<Shot> shots = scan(root, &folders);
        QVariantList list;
        list.reserve(shots.size());
        int n = 0;
        for (const Shot& shot : shots) {
            list.append(QVariantMap{ { "shotId", QStringLiteral("p%1").arg(n++) },
                                     { "file", QUrl::fromLocalFile(shot.path) },
                                     { "thumbnail", ContentImageProvider::fileUrl(shot.path) },
                                     { "name", shot.name },
                                     { "taken", shot.taken },
                                     { "width", shot.width },
                                     { "height", shot.height },
                                     { "world", shot.world } });
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, list, folders, root, generation] {
                if (!self || generation != self->m_generation)
                    return;
                self->m_all = list;
                // New pictures show up in the folder or in one below it.
                if (QFileInfo::exists(root)) {
                    QStringList watched = self->m_watcher.directories();
                    for (const QString& dir : QStringList{ root } + folders) {
                        if (!watched.contains(dir))
                            self->m_watcher.addPath(dir);
                    }
                }
                emit self->allChanged();
            },
            Qt::QueuedConnection);
    });
}

void InstanceScreenshots::useAsCover(const QVariant& shot)
{
    const QString file = pathOf(shot);
    if (file.isEmpty() || !m_item || !m_item->library())
        return;
    m_item->library()->setCover(m_item, QUrl::fromLocalFile(file));
    say(QStringLiteral("success"), tr("Cover changed"), tr("%1 now shows this screenshot in your library.").arg(m_item->name()));
}

void InstanceScreenshots::copy(const QVariant& shot)
{
    const QImage image(pathOf(shot));
    if (image.isNull())
        return;
    QGuiApplication::clipboard()->setImage(image);
    say(QStringLiteral("success"), tr("Screenshot copied"));
}

void InstanceScreenshots::open(const QVariant& shot)
{
    const QString file = pathOf(shot);
    if (!file.isEmpty())
        DesktopServices::openPath(file);
}

void InstanceScreenshots::openFolder()
{
    if (m_item)
        DesktopServices::openPath(folder(), true);
}

void InstanceScreenshots::remove(const QVariant& shot)
{
    const QString file = pathOf(shot);
    if (file.isEmpty())
        return;
    // To the recycle bin, so it can be fetched back; the message that follows offers to.
    QString inBin;
    if (Bin::toBin(file, &inBin) && !inBin.isEmpty()) {
        m_lastRemoved = file;
        m_lastInBin = inBin;
    } else {
        m_lastRemoved.clear();
        m_lastInBin.clear();
        if (QFileInfo::exists(file) && !QFile::remove(file)) {
            say(QStringLiteral("error"), tr("Could not delete the screenshot"));
            return;
        }
    }
    const bool undoable = !m_lastInBin.isEmpty();
    const QString name = QFileInfo(file).fileName();
    const QString id = shot.toMap().value(QStringLiteral("shotId")).toString();
    QVariantList next;
    for (const QVariant& value : std::as_const(m_all)) {
        if (value.toMap().value(QStringLiteral("shotId")).toString() != id)
            next.append(value);
    }
    m_all = next;
    emit allChanged();
    emit removed(name, undoable);
}

bool InstanceScreenshots::undoRemove()
{
    if (m_lastInBin.isEmpty() || m_lastRemoved.isEmpty())
        return false;
    const QString from = m_lastInBin;
    const QString to = m_lastRemoved;
    m_lastInBin.clear();
    m_lastRemoved.clear();
    // The bin may be on another drive, where a rename is not enough.
    if (!QFile::rename(from, to) && !(QFile::copy(from, to) && QFile::remove(from))) {
        say(QStringLiteral("error"), tr("Could not bring the screenshot back"), tr("It may still be in the recycle bin."));
        return false;
    }
    reload();
    return true;
}

}  // namespace Portal
