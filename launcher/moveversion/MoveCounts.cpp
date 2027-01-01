// SPDX-License-Identifier: GPL-3.0-only
#include "MoveCounts.h"

#include <QUrl>

#include <memory>
#include <utility>

#include "discover/DiscoverQuery.h"
#include "updates/KnownFiles.h"

namespace MoveVersion {

namespace {

constexpr int ATONCE = 3;

QUrl address(const QString& text)
{
    return QUrl::fromEncoded(text.toUtf8());
}

}  // namespace

MoveCounts::MoveCounts(const QList<Updates::Have>& haves, const QString& loader, const QStringList& versions, const QStringList& channels, QObject* parent)
    : QObject(parent), m_loader(loader), m_versions(versions), m_channels(channels), m_queue(versions)
{
    for (const Updates::Have& have : haves) {
        if (have.type == QLatin1String("mod") && !have.disabled && !Updates::KnownFiles::stranger(have.key))
            m_mods.append(have);
    }
}

void MoveCounts::fail(const QString& problem)
{
    if (m_ended)
        return;
    m_ended = true;
    m_running = false;
    m_problem = problem.isEmpty() ? QStringLiteral("failed") : problem;
    emit changed();
}

void MoveCounts::answered(const Discovery::Reply& reply, const std::function<void(const QByteArray&)>& read)
{
    if (m_ended)
        return;
    if (!reply.ok) {
        fail(reply.problem);
        return;
    }
    read(reply.body);
}

void MoveCounts::start()
{
    if (m_mods.isEmpty() || m_versions.isEmpty() || m_loader.isEmpty())
        return;
    m_running = true;
    emit changed();
    // What is there now: a file that is for several versions of the game needs no other.
    QList<Updates::Ask> asks;
    for (const Updates::Ask& ask : Updates::modrinthAsks(m_mods, { m_versions.constFirst(), m_loader }, m_channels)) {
        if (ask.kind == QLatin1String("current"))
            asks.append(ask);
    }
    asks += Updates::flameModAsks(m_mods);
    m_first = static_cast<int>(asks.size());
    const auto done = [this] {
        if (--m_first == 0)
            byProject();
    };
    for (const Updates::Ask& ask : std::as_const(asks)) {
        const bool flame = ask.site == QLatin1String("curseforge");
        Discovery::fetchPost(this, address((flame ? Discovery::curseforgeBase() : Discovery::modrinthBase()) + ask.path), ask.body, [this, flame, done](const Discovery::Reply& reply) {
            answered(reply, [&](const QByteArray& body) {
                if (flame) {
                    for (const QString& version : std::as_const(m_versions)) {
                        for (const QString& key : Updates::flameNewest(body, { version, m_loader }, m_channels).keys())
                            m_flame[version].insert(key);
                    }
                } else {
                    m_current.insert(Updates::parseModrinthByHash(body));
                }
                done();
            });
        });
    }
}

// One answer each says it for every version of the game.
void MoveCounts::byProject()
{
    const QList<Updates::Have> unknown = Updates::unknownByHash(m_mods, m_current);
    m_first = static_cast<int>(unknown.size());
    if (unknown.isEmpty()) {
        next();
        return;
    }
    for (const Updates::Have& have : unknown) {
        const QUrl url = Discovery::modrinthVersionsUrl(Discovery::modrinthBase(), Discovery::rawIdOfKey(have.key), {});
        Discovery::fetch(this, url, [this, key = have.key](const Discovery::Reply& reply) {
            Discovery::Reply answer = reply;
            if (!reply.ok && reply.status == 404) {
                answer.ok = true;
                answer.body.clear();
            }
            answered(answer, [&](const QByteArray& body) {
                m_builds.insert(key, Updates::parseModrinthVersions(body));
                if (--m_first == 0)
                    next();
            });
        });
    }
}

void MoveCounts::next()
{
    while (!m_ended && m_open < ATONCE && !m_queue.isEmpty()) {
        const QString version = m_queue.takeFirst();
        QList<Updates::Ask> asks;
        for (const Updates::Ask& ask : Updates::modrinthAsks(m_mods, { version, m_loader }, m_channels)) {
            if (ask.kind == QLatin1String("newest"))
                asks.append(ask);
        }
        if (asks.isEmpty()) {
            count(version, {});
            continue;
        }
        m_open++;
        auto found = std::make_shared<QSet<QString>>();
        auto left = std::make_shared<qsizetype>(asks.size());
        for (const Updates::Ask& ask : std::as_const(asks)) {
            Discovery::fetchPost(this, address(Discovery::modrinthBase() + ask.path), ask.body, [this, version, found, left](const Discovery::Reply& reply) {
                answered(reply, [&](const QByteArray& body) {
                    const QHash<QString, Updates::Build> builds = Updates::parseModrinthByHash(body);
                    for (auto it = builds.cbegin(); it != builds.cend(); ++it) {
                        if (it->listed())
                            found->insert(it.key());
                    }
                    if (--*left > 0)
                        return;
                    m_open--;
                    count(version, *found);
                    next();
                });
            });
        }
    }
    if (!m_ended && m_open == 0 && m_queue.isEmpty() && m_running) {
        m_running = false;
        emit changed();
    }
}

void MoveCounts::count(const QString& version, const QSet<QString>& found)
{
    const Discovery::Target target{ version, m_loader };
    const QSet<QString> flame = m_flame.value(version);
    int ready = 0;
    for (const Updates::Have& have : std::as_const(m_mods)) {
        const Updates::Build now = m_current.value(have.hash);
        if (Updates::newestThatFits(m_builds.value(have.key), have.type, target, m_channels).valid() || found.contains(have.hash) || flame.contains(have.key) || (now.valid() && Discovery::versionFits(have.type, now.gameVersions, now.loaders, target)))
            ready++;
    }
    m_ready.insert(version, ready);
    emit changed();
}

}  // namespace MoveVersion
