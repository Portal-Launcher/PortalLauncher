// SPDX-License-Identifier: GPL-3.0-only
#include "TargetLook.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <utility>

#include "KnownFiles.h"
#include "discover/DiscoverQuery.h"

namespace Updates {

namespace {

constexpr int DEEP = 4;  // a library of a library of a library

QUrl address(const QString& text)
{
    return QUrl::fromEncoded(text.toUtf8());
}

bool isFlame(const QString& key)
{
    return Discovery::sourceOfKey(key) == QLatin1String("curseforge");
}

}  // namespace

TargetLook::TargetLook(QList<Have> haves, Discovery::Target target, QStringList channels, QObject* parent)
    : QObject(parent), m_target(std::move(target)), m_channels(std::move(channels))
{
    for (const Have& have : std::as_const(haves)) {
        if (KnownFiles::stranger(have.key))
            continue;
        m_haves.append(have);
    }
}

void TargetLook::end(const QString& problem)
{
    if (m_ended)
        return;
    m_ended = true;
    emit finished(problem);
}

// One answer of a round. The last one goes on to what comes next.
void TargetLook::part(const Discovery::Reply& reply, const std::function<void(const QByteArray&)>& read)
{
    if (m_ended)
        return;
    if (!reply.ok) {
        end(reply.problem.isEmpty() ? QStringLiteral("failed") : reply.problem);
        return;
    }
    read(reply.body);
    if (--m_pending == 0) {
        // Taken out first: the step sets the one after it.
        const auto next = std::exchange(m_next, {});
        next();
    }
}

void TargetLook::start()
{
    m_ended = false;
    for (const Have& have : std::as_const(m_haves))
        m_here.insert(have.key);
    const QList<Ask> modrinth = modrinthAsks(m_haves, m_target, m_channels);
    const QList<Ask> flame = flameModAsks(m_haves);
    m_next = [this] { byProject(); };
    m_pending = static_cast<int>(modrinth.size() + flame.size());
    if (m_pending == 0) {
        QMetaObject::invokeMethod(this, [this] { end({}); }, Qt::QueuedConnection);
        return;
    }
    for (const Ask& ask : modrinth) {
        const bool current = ask.kind == QLatin1String("current");
        Discovery::fetchPost(this, address(Discovery::modrinthBase() + ask.path), ask.body, [this, current](const Discovery::Reply& reply) {
            part(reply, [this, current](const QByteArray& body) {
                const QHash<QString, Build> found = parseModrinthByHash(body);
                for (const Have& have : std::as_const(m_haves)) {
                    if (const auto build = found.constFind(have.hash); build != found.constEnd() && !have.hash.isEmpty() && (current || build->listed()))
                        (current ? m_current : m_newest).insert(have.key, *build);
                }
            });
        });
    }
    for (const Ask& ask : flame) {
        Discovery::fetchPost(this, address(Discovery::curseforgeBase() + ask.path), ask.body, [this](const Discovery::Reply& reply) {
            part(reply, [this](const QByteArray& body) { m_flameNewest.insert(flameNewest(body, m_target, m_channels)); });
        });
    }
}

// The ones Modrinth does not know by their hash, by their project.
void TargetLook::byProject()
{
    QHash<QString, Build> known;
    for (const Have& have : std::as_const(m_haves)) {
        if (m_current.contains(have.key))
            known.insert(have.hash, m_current.value(have.key));
    }
    const QList<Have> unknown = unknownByHash(m_haves, known);
    if (unknown.isEmpty()) {
        flameFiles();
        return;
    }
    m_next = [this] { flameFiles(); };
    m_pending = static_cast<int>(unknown.size());
    for (const Have& have : unknown) {
        const QUrl url = Discovery::modrinthVersionsUrl(Discovery::modrinthBase(), Discovery::rawIdOfKey(have.key), { m_target.mcVersion, {} });
        Discovery::fetch(this, url, [this, have](const Discovery::Reply& reply) {
            // A project that was taken down has nothing for it.
            Discovery::Reply answer = reply;
            if (!reply.ok && reply.status == 404) {
                answer.ok = true;
                answer.body.clear();
            }
            part(answer, [&](const QByteArray& body) {
                const QList<Build> builds = parseModrinthVersions(body);
                for (const Build& build : builds) {
                    if (build.id == have.versionId)
                        m_current.insert(have.key, build);
                }
                if (const Build best = newestThatFits(builds, have.type, m_target, m_channels); best.valid())
                    m_newest.insert(have.key, best);
            });
        });
    }
}

void TargetLook::flameFiles()
{
    QStringList files;
    for (const Have& have : std::as_const(m_haves)) {
        if (!isFlame(have.key))
            continue;
        files.append(have.versionId);
        if (m_flameNewest.contains(have.key))
            files.append(m_flameNewest.value(have.key));
    }
    files.removeDuplicates();
    const auto then = [this] {
        for (const Build& build : std::as_const(m_newest))
            wantedBy(build);
        needs(0);
    };
    const QList<Ask> asks = flameFileAsks(files);
    if (asks.isEmpty()) {
        then();
        return;
    }
    m_next = then;
    m_pending = static_cast<int>(asks.size());
    for (const Ask& ask : asks) {
        Discovery::fetchPost(this, address(Discovery::curseforgeBase() + ask.path), ask.body, [this](const Discovery::Reply& reply) {
            part(reply, [this](const QByteArray& body) {
                for (const Build& build : parseFlameFiles(body)) {
                    for (const Have& have : std::as_const(m_haves)) {
                        if (have.key != build.key)
                            continue;
                        if (build.id == have.versionId)
                            m_current.insert(have.key, build);
                        if (build.id == m_flameNewest.value(have.key) && build.listed())
                            m_newest.insert(have.key, build);
                    }
                }
            });
        });
    }
}

void TargetLook::wantedBy(const Build& build)
{
    for (const Build::Need& need : build.needs) {
        if (need.kind != QLatin1String("required") || need.key.isEmpty())
            continue;
        const QString key = needOn(need.key, m_target.loader, m_here);
        if (!m_here.contains(key) && m_wanted.value(key).isEmpty())
            m_wanted.insert(key, key == need.key ? need.versionId : QString());
    }
}

void TargetLook::follow(const QList<Build>& builds)
{
    m_ended = false;
    for (const Build& build : builds)
        wantedBy(build);
    QMetaObject::invokeMethod(this, [this] { needs(0); }, Qt::QueuedConnection);
}

void TargetLook::needs(int depth)
{
    if (m_ended)
        return;
    const QHash<QString, QString> missing = std::exchange(m_wanted, {});
    if (missing.isEmpty() || depth >= DEEP) {
        nameThem();
        return;
    }
    m_pending = static_cast<int>(missing.size());
    m_next = [this, depth] { needs(depth + 1); };
    const QStringList loaders = loadersThatRun(m_target.loader, m_target.mcVersion);
    for (auto it = missing.cbegin(); it != missing.cend(); ++it) {
        m_here.insert(it.key());
        m_asked.insert(it.key());
        const bool flame = isFlame(it.key());
        const Discovery::VersionScope scope{ m_target.mcVersion, loaders };
        const QString raw = Discovery::rawIdOfKey(it.key());
        const QUrl url = flame ? Discovery::curseforgeFilesUrl(Discovery::curseforgeBase(), raw, scope, 0, 50) : Discovery::modrinthVersionsUrl(Discovery::modrinthBase(), raw, scope);
        Discovery::fetch(this, url, [this, flame, loaders, exact = it.value()](const Discovery::Reply& reply) {
            // A library its author took down is one that cannot be had, and no reason to give up on all the rest.
            if (!reply.ok && reply.status == 404) {
                Discovery::Reply none = reply;
                none.ok = true;
                none.body.clear();
                part(none, [](const QByteArray&) {});
                return;
            }
            part(reply, [&](const QByteArray& body) {
                const QJsonDocument document = QJsonDocument::fromJson(body);
                QList<Build> builds;
                for (const QJsonValue& value : flame ? document.object().value(QStringLiteral("data")).toArray() : document.array())
                    builds.append(flame ? flameBuild(value.toObject()) : modrinthBuild(value.toObject()));
                const Build best = buildForNeed(builds, exact, loaders, m_channels);
                if (!best.valid())
                    return;
                m_needed.insert(best.key, best);
                wantedBy(best);
            });
        });
    }
}

void TargetLook::nameThem()
{
    QStringList modrinth;
    QList<Have> flame;
    // The ones there is no build of as well: what waits for them says so by name.
    for (const QString& key : std::as_const(m_asked)) {
        if (m_names.contains(key))
            continue;
        if (isFlame(key)) {
            Have have;
            have.key = key;
            flame.append(have);
        } else {
            modrinth.append(key);
        }
    }
    const QList<Ask> asks = flameModAsks(flame);
    m_pending = static_cast<int>(asks.size()) + (modrinth.isEmpty() ? 0 : 1);
    if (m_pending == 0) {
        end({});
        return;
    }
    // Only the names are missing when this does not work.
    const auto read = [this](const Discovery::Reply& reply, const std::function<void(const QJsonDocument&)>& take) {
        if (m_ended)
            return;
        if (reply.ok)
            take(QJsonDocument::fromJson(reply.body));
        if (--m_pending == 0)
            end({});
    };
    if (!modrinth.isEmpty()) {
        Discovery::fetch(this, address(Discovery::modrinthBase() + QStringLiteral("/projects?ids=") + Discovery::idList(modrinth)), [this, read](const Discovery::Reply& reply) {
            read(reply, [this](const QJsonDocument& document) {
                for (const QJsonValue& value : document.array()) {
                    const QJsonObject project = value.toObject();
                    m_names.insert(project.value(QStringLiteral("id")).toString(), { project.value(QStringLiteral("title")).toString(), project.value(QStringLiteral("slug")).toString() });
                }
            });
        });
    }
    for (const Ask& ask : asks) {
        Discovery::fetchPost(this, address(Discovery::curseforgeBase() + ask.path), ask.body, [this, read](const Discovery::Reply& reply) {
            read(reply, [this](const QJsonDocument& document) {
                for (const QJsonValue& value : document.object().value(QStringLiteral("data")).toArray()) {
                    const QJsonObject mod = value.toObject();
                    m_names.insert(Discovery::projectKey(QStringLiteral("curseforge"), QString::number(mod.value(QStringLiteral("id")).toInteger())),
                                   { mod.value(QStringLiteral("name")).toString(), mod.value(QStringLiteral("slug")).toString() });
                }
            });
        });
    }
}

}  // namespace Updates
