// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceItem.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>
#include <QtConcurrentRun>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "ShellLibrary.h"
#include "launch/LaunchTask.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"

namespace Portal {

namespace {

QString loaderName(const QString& uid)
{
    if (uid == QLatin1String("net.fabricmc.fabric-loader"))
        return QStringLiteral("Fabric");
    if (uid == QLatin1String("org.quiltmc.quilt-loader"))
        return QStringLiteral("Quilt");
    if (uid == QLatin1String("net.neoforged"))
        return QStringLiteral("NeoForge");
    if (uid == QLatin1String("net.minecraftforge"))
        return QStringLiteral("Forge");
    if (uid == QLatin1String("com.mumfrey.liteloader"))
        return QStringLiteral("LiteLoader");
    return {};
}

qint64 stampOf(const QString& path)
{
    const QFileInfo info(path);
    return info.exists() ? info.lastModified().toMSecsSinceEpoch() : 0;
}

// Mean colour of a picture, read small. Safe to call from a worker thread.
QColor averageColor(const QString& path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize full = reader.size();
    if (full.isValid())
        reader.setScaledSize(full.scaled(64, 36, Qt::KeepAspectRatio));
    QImage image = reader.read();
    if (image.isNull())
        return QColor(Qt::transparent);
    image = image.scaled(32, 18, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    quint64 r = 0, g = 0, b = 0;
    for (int y = 0; y < image.height(); y++) {
        const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); x++) {
            r += qRed(line[x]);
            g += qGreen(line[x]);
            b += qBlue(line[x]);
        }
    }
    const quint64 n = static_cast<quint64>(image.width()) * static_cast<quint64>(image.height());
    return QColor(static_cast<int>(r / n), static_cast<int>(g / n), static_cast<int>(b / n));
}

// Runs on a worker thread: only plain files, no launcher objects.
Store::Details scan(const QString& root, const QString& gameRoot, const Store::Details& cached, bool force)
{
    const QString packPath = root + QStringLiteral("/mmc-pack.json");
    const QString modsPath = gameRoot + QStringLiteral("/mods");
    const QString shotsPath = gameRoot + QStringLiteral("/screenshots");

    const qint64 stamp = std::max({ stampOf(packPath), stampOf(modsPath), stampOf(shotsPath) });
    // A cache from before screenshots had a colour is not complete.
    const bool complete = cached.screenshot.isEmpty() || !cached.shotColor.isEmpty();
    if (!force && cached.stamp == stamp && stamp != 0 && complete)
        return cached;

    Store::Details out;
    out.stamp = stamp;

    QFile pack(packPath);
    if (pack.open(QIODevice::ReadOnly)) {
        const QJsonArray components = QJsonDocument::fromJson(pack.readAll()).object()["components"].toArray();
        for (const auto& value : components) {
            const QJsonObject component = value.toObject();
            const QString uid = component["uid"].toString();
            QString version = component["version"].toString();
            if (version.isEmpty())
                version = component["cachedVersion"].toString();
            if (uid == QLatin1String("net.minecraft")) {
                out.mcVersion = version;
            } else if (const QString loader = loaderName(uid); !loader.isEmpty()) {
                out.loader = loader;
                out.loaderVersion = version;
            }
        }
    }

    const QDir mods(modsPath);
    if (mods.exists())
        out.modCount = static_cast<int>(mods.entryList({ QStringLiteral("*.jar") }, QDir::Files).size());

    const QDir shots(shotsPath);
    if (shots.exists()) {
        const QFileInfoList newest = shots.entryInfoList({ QStringLiteral("*.png") }, QDir::Files, QDir::Time);
        if (!newest.isEmpty())
            out.screenshot = newest.first().absoluteFilePath();
    }
    if (!out.screenshot.isEmpty()) {
        if (out.screenshot == cached.screenshot && !cached.shotColor.isEmpty()) {
            out.shotColor = cached.shotColor;
        } else {
            const QColor color = averageColor(out.screenshot);
            out.shotColor = color.alpha() > 0 ? color.name() : QString();
        }
    }
    return out;
}

}  // namespace

InstanceItem::InstanceItem(BaseInstance* instance, Library* library)
    : QObject(library), m_instance(instance), m_library(library), m_id(instance->id())
{
    m_details = library->store()->details(m_id);
    m_created = static_cast<double>(QFileInfo(instance->instanceRoot()).birthTime().toMSecsSinceEpoch());
    m_busy = instance->isRunning();
    refreshCoverColor();

    connect(instance, &BaseInstance::propertiesChanged, this, [this] { emit changed(); });
    connect(instance, &BaseInstance::runningStatusChanged, this, [this](bool running) {
        if (running) {
            setActivity(true, m_gameUp);
        } else {
            m_progress = 0;
            m_stage.clear();
            emit progressChanged();
            setActivity(false, false);
            // A session usually leaves new screenshots and a new mod set behind.
            refreshDetails();
            emit changed();
        }
    });
    connect(instance, &BaseInstance::minecraftRunningChanged, this, [this](bool up) { setActivity(m_busy || up, up); });
    connect(instance, &BaseInstance::launchTaskChanged, this, &InstanceItem::attachLaunchTask);
}

QString InstanceItem::name() const
{
    return m_instance ? m_instance->name() : QString();
}

void InstanceItem::setName(const QString& name)
{
    const QString clean = name.trimmed();
    if (!m_instance || clean.isEmpty() || clean == m_instance->name())
        return;
    m_instance->setName(clean);
    // The default cover depends on the name.
    notifyCover();
}

QString InstanceItem::iconKey() const
{
    return m_instance ? m_instance->iconKey() : QString();
}

QUrl InstanceItem::icon() const
{
    QUrl url;
    url.setScheme(QStringLiteral("image"));
    url.setHost(QStringLiteral("icon"));
    url.setPath(QLatin1Char('/') + iconKey());
    url.setQuery(QStringLiteral("v=%1").arg(m_iconRevision));
    return url;
}

QString InstanceItem::group() const
{
    return APPLICATION->instances()->getInstanceGroup(m_id);
}

QUrl InstanceItem::cover() const
{
    const QString chosen = m_library->store()->cover(m_id);
    if (chosen.startsWith(QLatin1String("art:")))
        return m_library->artUrl(chosen.mid(4));
    if (!chosen.isEmpty() && QFileInfo::exists(chosen))
        return QUrl::fromLocalFile(chosen);
    if (shotIsUsable())
        return QUrl::fromLocalFile(m_details.screenshot);
    return m_library->defaultArtFor(name(), m_coverStep);
}

bool InstanceItem::shotIsUsable() const
{
    if (m_details.screenshot.isEmpty() || !m_library->screenshotCovers())
        return false;
    // Its colour is read a moment after the picture is found; until then it counts.
    const QColor mean(m_details.shotColor);
    return !mean.isValid() || mean.valueF() > 0.05;
}

bool InstanceItem::usesDefaultCover() const
{
    const QString chosen = m_library->store()->cover(m_id);
    if (chosen.startsWith(QLatin1String("art:")))
        return false;
    if (!chosen.isEmpty() && QFileInfo::exists(chosen))
        return false;
    return !shotIsUsable();
}

void InstanceItem::setCoverStep(int step)
{
    if (m_coverStep == step)
        return;
    m_coverStep = step;
    if (usesDefaultCover())
        emit coverChanged();
}

QColor InstanceItem::coverColor() const
{
    const QString chosen = m_library->store()->cover(m_id);
    if (chosen.startsWith(QLatin1String("art:"))) {
        const QColor art = m_library->artColor(chosen.mid(4));
        return art.isValid() ? art : QColor(Qt::transparent);
    }
    if (!chosen.isEmpty() && QFileInfo::exists(chosen))
        return m_customColor.isValid() ? m_customColor : QColor(Qt::transparent);
    if (shotIsUsable()) {
        const QColor shot(m_details.shotColor);
        return shot.isValid() ? shot : QColor(Qt::transparent);
    }
    const QColor art = m_library->artColor(m_library->defaultArtName(name(), m_coverStep));
    return art.isValid() ? art : QColor(Qt::transparent);
}

void InstanceItem::notifyCover()
{
    refreshCoverColor();
    emit coverChanged();
}

// A cover from a file of the person's own: read it once, off the GUI thread.
void InstanceItem::refreshCoverColor()
{
    const QString chosen = m_library->store()->cover(m_id);
    const QString path = !chosen.isEmpty() && !chosen.startsWith(QLatin1String("art:")) && QFileInfo::exists(chosen) ? chosen : QString();
    if (path == m_customColorPath)
        return;
    m_customColorPath = path;
    m_customColor = QColor(Qt::transparent);
    if (path.isEmpty())
        return;
    QPointer<InstanceItem> self(this);
    (void)QtConcurrent::run([self, path] {
        const QColor color = averageColor(path);
        QMetaObject::invokeMethod(
            qApp,
            [self, path, color] {
                if (self && self->m_customColorPath == path) {
                    self->m_customColor = color;
                    emit self->coverChanged();
                }
            },
            Qt::QueuedConnection);
    });
}

bool InstanceItem::coverPixelated() const
{
    const QString chosen = m_library->store()->cover(m_id);
    if (chosen.startsWith(QLatin1String("art:")))
        return true;
    if (!chosen.isEmpty() && QFileInfo::exists(chosen))
        return false;
    return !shotIsUsable();
}

double InstanceItem::lastPlayed() const
{
    return m_instance ? static_cast<double>(m_instance->lastLaunch()) : 0;
}

int InstanceItem::playtime() const
{
    return m_instance ? static_cast<int>(m_instance->totalTimePlayed()) : 0;
}

bool InstanceItem::pinned() const
{
    return m_library->store()->isPinned(m_id);
}

int InstanceItem::updateCount() const
{
    return m_instance && m_instance->hasUpdateAvailable() ? 1 : 0;
}

QString InstanceItem::shareRole() const
{
    if (!m_instance)
        return {};
    return ModrinthShared::cachedShareInfo(m_instance->instanceRoot()).role;
}

bool InstanceItem::broken() const
{
    return m_instance && m_instance->hasVersionBroken();
}

QString InstanceItem::notes() const
{
    return m_instance ? m_instance->notes() : QString();
}

void InstanceItem::setNotes(const QString& notes)
{
    if (m_instance && m_instance->notes() != notes)
        m_instance->setNotes(notes);
}

QString InstanceItem::folder() const
{
    return m_instance ? m_instance->instanceRoot() : QString();
}

void InstanceItem::markLaunchRequested()
{
    m_progress = 0;
    m_stage = tr("Getting ready");
    emit progressChanged();
    setActivity(true, false);
}

void InstanceItem::markLaunchOver()
{
    if (m_instance && m_instance->isRunning())
        return;
    setActivity(false, false);
}

void InstanceItem::bumpIcon()
{
    m_iconRevision++;
    emit changed();
}

void InstanceItem::setActivity(bool busy, bool gameUp)
{
    if (m_busy == busy && m_gameUp == gameUp)
        return;
    m_busy = busy;
    m_gameUp = gameUp;
    emit activityChanged();
    m_library->activityChangedFor(this);
}

void InstanceItem::attachLaunchTask(LaunchTask* task)
{
    if (!task)
        return;
    connect(task, &Task::progress, this, [this](qint64 current, qint64 total) {
        m_progress = total > 0 ? static_cast<double>(current) / static_cast<double>(total) : 0;
        emit progressChanged();
    });
    connect(task, &Task::status, this, [this](const QString& status) {
        m_stage = status;
        emit progressChanged();
    });
    // Steps that download things hand their own task over for progress.
    connect(task, &LaunchTask::requestProgress, this, [this](Task* step) {
        if (!step)
            return;
        connect(step, &Task::progress, this, [this](qint64 current, qint64 total) {
            m_progress = total > 0 ? static_cast<double>(current) / static_cast<double>(total) : 0;
            emit progressChanged();
        });
        connect(step, &Task::status, this, [this](const QString& status) {
            m_stage = status;
            emit progressChanged();
        });
    });
}

void InstanceItem::refreshDetails(bool force)
{
    if (!m_instance || m_scanning)
        return;
    m_scanning = true;
    const QString root = m_instance->instanceRoot();
    const QString gameRoot = m_instance->gameRoot();
    const Store::Details cached = m_details;
    QPointer<InstanceItem> self(this);
    (void)QtConcurrent::run([self, root, gameRoot, cached, force] {
        const Store::Details fresh = scan(root, gameRoot, cached, force);
        QMetaObject::invokeMethod(
            qApp,
            [self, fresh] {
                if (self)
                    self->applyDetails(fresh);
            },
            Qt::QueuedConnection);
    });
}

void InstanceItem::applyDetails(const Store::Details& details)
{
    m_scanning = false;
    const bool sameFacts = details.mcVersion == m_details.mcVersion && details.loader == m_details.loader &&
                           details.loaderVersion == m_details.loaderVersion && details.modCount == m_details.modCount;
    const bool sameShot = details.screenshot == m_details.screenshot && details.shotColor == m_details.shotColor;
    const bool sameStamp = details.stamp == m_details.stamp;
    m_details = details;
    if (!sameStamp || !sameFacts || !sameShot)
        m_library->store()->setDetails(m_id, details);
    if (!sameFacts)
        emit detailsChanged();
    if (!sameShot)
        emit coverChanged();
}

}  // namespace Portal
