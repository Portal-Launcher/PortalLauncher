// SPDX-License-Identifier: GPL-3.0-only
#include "PlayedWith.h"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTimer>

#include <algorithm>
#include <memory>

#include "Application.h"
#include "DiscoverBackend.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "discover/DiscoverMatch.h"

namespace Portal {

namespace {

// Shorter than this is a start that was thought better of.
constexpr qint64 kLeastSeconds = 60;

QString recordFile()
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("portal-played.json"));
}

// The pack an instance was made from, by the name Discover has for it.
QString packKey(const InstanceItem* item)
{
    const QVariantMap pack = item->pack();
    const QString type = pack.value(QStringLiteral("type")).toString();
    const QString project = pack.value(QStringLiteral("project")).toString();
    if (project.isEmpty())
        return {};
    return type == QLatin1String("flame") ? Discovery::projectKey(QStringLiteral("curseforge"), project) : type == QLatin1String("modrinth") ? project : QString();
}

}  // namespace

PlayedWith::PlayedWith(Window* window) : QObject(window), m_window(window), m_library(window->library())
{
    QFile file(recordFile());
    if (file.open(QIODevice::ReadOnly))
        m_record = Discovery::PlayedRecord(QJsonDocument::fromJson(file.readAll()).object());
    connect(m_library, &Library::runningChanged, this, &PlayedWith::look);
    look();
}

PlayedWith* PlayedWith::of(Window* window)
{
    if (!window)
        return nullptr;
    auto* there = window->findChild<PlayedWith*>(QString(), Qt::FindDirectChildrenOnly);
    return there ? there : new PlayedWith(window);
}

void PlayedWith::look()
{
    for (const InstanceItem* item : m_library->instances()) {
        const QString id = item->instanceId();
        const auto playing = m_playing.constFind(id);
        if (item->running() && playing == m_playing.constEnd()) {
            m_playing.insert(id, item->playtime());
        } else if (!item->running() && playing != m_playing.constEnd()) {
            const qint64 before = playing.value();
            m_playing.remove(id);
            // The hours are added up just after the game says that it is over.
            QTimer::singleShot(3000, this, [this, id, before] { ended(id, before); });
        }
    }
}

void PlayedWith::ended(const QString& instanceId, qint64 before)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    const qint64 seconds = item ? item->playtime() - before : 0;
    if (seconds < kLeastSeconds)
        return;
    const QString game = item->versionKnown() ? item->mcVersion() : QString();
    const qint64 at = QDateTime::currentMSecsSinceEpoch();
    m_record.add(packKey(item), seconds, item->pack().value(QStringLiteral("version")).toString(), game, at);
    write();

    Discover* discover = Discover::active() ? Discover::active() : Discover::ensure(m_library, m_window->app(), m_window);
    if (!discover)
        return;
    // Its files may have to be read first.
    auto* wait = new QTimer(this);
    auto tries = std::make_shared<int>(0);
    connect(wait, &QTimer::timeout, this, [this, wait, tries, instanceId, seconds, game, at] {
        Discover* there = Discover::active();
        const bool ready = there && there->contentReady(instanceId);
        if (!ready && there && ++(*tries) < 120)
            return;
        wait->stop();
        wait->deleteLater();
        if (!ready)
            return;
        // One project may have more than one file here, and was played once.
        QHash<QString, QString> with;
        for (const Discovery::Installed& one : there->contentOf(instanceId)) {
            if (!one.off)
                with.insert(one.key, one.versionNumber);
        }
        for (auto it = with.constBegin(); it != with.constEnd(); ++it)
            m_record.add(it.key(), seconds, it.value(), game, at);
        write();
    });
    wait->start(500);
}

void PlayedWith::beginSoon(Discover* discover)
{
    if (m_beginning)
        return;
    m_beginning = true;
    QTimer::singleShot(400, discover, [this, discover] {
        m_beginning = false;
        beginWith(discover);
    });
}

void PlayedWith::beginWith(Discover* discover)
{
    if (m_record.begun() || !m_library->loaded() || !m_playing.isEmpty())
        return;
    QHash<QString, Discovery::PlayedRecord::One> before;
    const auto take = [&before](const QString& key, const InstanceItem* item, const QString& version) {
        if (key.isEmpty() || item->playtime() <= 0)
            return;
        Discovery::PlayedRecord::One& one = before[key];
        one.seconds += item->playtime();
        const auto last = static_cast<qint64>(item->lastPlayed());
        if (last >= one.last) {
            one.last = last;
            one.version = version;
            one.game = item->versionKnown() ? item->mcVersion() : QString();
        }
    };
    for (const InstanceItem* item : m_library->instances()) {
        if (!discover->contentReady(item->instanceId()))
            return;
        take(packKey(item), item, item->pack().value(QStringLiteral("version")).toString());
        QSet<QString> counted;
        for (const Discovery::Installed& one : discover->contentOf(item->instanceId())) {
            if (counted.contains(one.key))
                continue;
            counted.insert(one.key);
            take(one.key, item, one.versionNumber);
        }
    }
    m_record.begin(before);
    write();
}

void PlayedWith::write()
{
    if (m_record.writable()) {
        QSaveFile file(recordFile());
        if (file.open(QIODevice::WriteOnly)) {
            file.write(QJsonDocument(m_record.json()).toJson(QJsonDocument::Compact));
            file.commit();
        }
    }
    emit changed();
}

}  // namespace Portal
