// SPDX-License-Identifier: GPL-3.0-only
#include "InstancePackNotes.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

#include "BaseInstance.h"
#include "InstanceContent.h"
#include "InstanceItem.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverMatch.h"
#include "packsource/GitHubAsk.h"
#include "packsource/GitHubPacks.h"

namespace Portal {

namespace {

// Notes already fetched in this run, by site, pack and version. An empty text means the site has none.
QHash<QString, QString>& known()
{
    static QHash<QString, QString> notes;
    return notes;
}

}  // namespace

InstancePackNotes::InstancePackNotes(QObject* parent) : QObject(parent) {}

QObject* InstancePackNotes::instance() const
{
    return m_item;
}

void InstancePackNotes::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    m_item = item;
    // A check that finds a newer version, or an update that installs one, changes what there is to read about.
    if (m_item)
        connect(m_item, &InstanceItem::changed, this, &InstancePackNotes::refresh);
    emit instanceChanged();
    refresh();
}

void InstancePackNotes::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    emit activeChanged();
    refresh();
}

QString InstancePackNotes::updateVersion() const
{
    BaseInstance* inst = m_item ? m_item->instance() : nullptr;
    return inst && inst->isManagedPack() && inst->hasUpdateAvailable() ? inst->updateAvailableVersion() : QString();
}

QString InstancePackNotes::projectKey() const
{
    if (!m_item || m_item->packProject().isEmpty())
        return {};
    return Discovery::projectKey(Discovery::sourceOfPack(m_item->packType()), m_item->packProject());
}

void InstancePackNotes::set(const QString& state, const QString& notes)
{
    if (m_state == state && m_notes == notes)
        return;
    m_state = state;
    m_notes = notes;
    emit changed();
}

void InstancePackNotes::refresh()
{
    BaseInstance* inst = m_item ? m_item->instance() : nullptr;
    const QString project = m_item ? m_item->packProject() : QString();
    const QString type = m_item ? m_item->packType() : QString();
    if (!inst || project.isEmpty() || (type != QLatin1String("modrinth") && type != QLatin1String("flame") && type != GitHubPacks::kType)) {
        m_key.clear();
        m_version.clear();
        m_forUpdate = false;
        set(QString(), QString());
        emit changed();
        return;
    }
    const QString waiting = updateVersion();
    const bool forUpdate = !waiting.isEmpty();
    const QString version = forUpdate ? waiting : inst->getManagedPackVersionName();
    // The installed version is known by its id; the newer one only by its name.
    const QString versionId = forUpdate ? QString() : inst->getManagedPackVersionID();
    const QString key = type + QLatin1Char('|') + project + QLatin1Char('|') + (forUpdate ? QStringLiteral("name:") + waiting : QStringLiteral("id:") + versionId);
    const bool moved = key != m_key || version != m_version || forUpdate != m_forUpdate;
    m_key = key;
    m_version = version;
    m_forUpdate = forUpdate;
    if (version.isEmpty() && versionId.isEmpty()) {
        set(QString(), QString());
    } else if (const auto found = known().constFind(key); found != known().constEnd()) {
        set(found.value().isEmpty() ? QStringLiteral("none") : QStringLiteral("ready"), found.value());
    } else if (m_active) {
        if (moved || m_state != QLatin1String("loading")) {
            set(QStringLiteral("loading"), QString());
            ask();
        }
    } else {
        set(QString(), QString());
    }
    if (moved)
        emit changed();
}

int InstancePackNotes::flameFileFor(const QByteArray& filesJson, const QString& versionName)
{
    const QJsonArray files = QJsonDocument::fromJson(filesJson).object().value(QLatin1String("data")).toArray();
    if (versionName.isEmpty())
        return 0;
    // The site lists the newest first, and a pack's files carry the version in their name.
    for (const QJsonValue& value : files) {
        const QJsonObject file = value.toObject();
        if (file.value(QLatin1String("displayName")).toString().contains(versionName, Qt::CaseInsensitive) ||
            file.value(QLatin1String("fileName")).toString().contains(versionName, Qt::CaseInsensitive))
            return file.value(QLatin1String("id")).toInt();
    }
    return 0;
}

void InstancePackNotes::ask()
{
    BaseInstance* inst = m_item->instance();
    const QString key = m_key;
    const QString project = m_item->packProject();
    const QString version = m_version;
    const bool modrinth = m_item->packType() == QLatin1String("modrinth");
    const QString versionId = m_forUpdate ? QString() : inst->getManagedPackVersionID();

    if (m_item->packType() == GitHubPacks::kType) {
        GitHubPacks::askReleases(this, project, GitHubPacks::Ask::Seldom, [this, key, project, version, versionId](const Discovery::Reply& reply) {
            if (!reply.ok) {
                if (key == m_key)
                    set(QString(), QString());
                return;
            }
            QString notes;
            for (const Discovery::ParsedVersion& one : GitHubPacks::readReleases(reply.body, project).packs) {
                if (versionId.isEmpty() ? one.indexed.version == version : one.indexed.fileId.toString() == versionId) {
                    notes = one.indexed.changelog;
                    break;
                }
            }
            finish(key, notes);
        });
        return;
    }

    if (modrinth) {
        if (!versionId.isEmpty()) {
            Discovery::fetchKept(this, QUrl(Discovery::modrinthBase() + QStringLiteral("/version/") + versionId), [this, key](const Discovery::Reply& reply) {
                if (reply.ok || reply.problem == QLatin1String("notFound"))
                    finish(key, QJsonDocument::fromJson(reply.body).object().value(QLatin1String("changelog")).toString());
                else if (key == m_key)
                    set(QString(), QString());
            });
            return;
        }
        Discovery::fetchKept(this, QUrl(Discovery::modrinthBase() + QStringLiteral("/project/") + project + QStringLiteral("/version")), [this, key, version](const Discovery::Reply& reply) {
            if (!reply.ok) {
                if (key == m_key)
                    set(QString(), QString());
                return;
            }
            QString notes;
            for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).array()) {
                const QJsonObject entry = value.toObject();
                if (entry.value(QLatin1String("version_number")).toString() == version || entry.value(QLatin1String("name")).toString() == version) {
                    notes = entry.value(QLatin1String("changelog")).toString();
                    break;
                }
            }
            finish(key, notes);
        });
        return;
    }

    auto changelog = [this, key, project](int fileId) {
        if (fileId <= 0) {
            finish(key, QString());
            return;
        }
        const QString url = Discovery::curseforgeBase() + QStringLiteral("/mods/") + project + QStringLiteral("/files/") + QString::number(fileId) + QStringLiteral("/changelog");
        Discovery::fetchKept(this, QUrl(url), [this, key](const Discovery::Reply& reply) {
            if (reply.ok || reply.problem == QLatin1String("notFound"))
                finish(key, QJsonDocument::fromJson(reply.body).object().value(QLatin1String("data")).toString());
            else if (key == m_key)
                set(QString(), QString());
        });
    };
    if (versionId.toInt() > 0) {
        changelog(versionId.toInt());
        return;
    }
    QUrl files(Discovery::curseforgeBase() + QStringLiteral("/mods/") + project + QStringLiteral("/files"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("pageSize"), QStringLiteral("30"));
    files.setQuery(query);
    Discovery::fetchKept(this, files, [this, key, version, changelog](const Discovery::Reply& reply) {
        if (!reply.ok) {
            if (key == m_key)
                set(QString(), QString());
            return;
        }
        changelog(flameFileFor(reply.body, version));
    });
}

void InstancePackNotes::finish(const QString& key, const QString& notes)
{
    const QString plain = InstanceContent::plainNotes(notes);
    known().insert(key, plain);
    if (key == m_key)
        set(plain.isEmpty() ? QStringLiteral("none") : QStringLiteral("ready"), plain);
}

}  // namespace Portal
