// SPDX-License-Identifier: GPL-3.0-only
// The part of Discover that Play uses: what the mods of an instance say they need on their own pages, and
// putting that in through the same queue as everything else.
#include "DiscoverBackend.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUrl>

#include "DiscoverJob.h"
#include "discover/DiscoverFetch.h"

namespace Portal {

void Discover::whatTheyNeed(const QString& instanceId, const QStringList& sha1, std::function<void(const QHash<QString, QList<Discovery::Require>>&)> done)
{
    const QByteArray body = QJsonDocument(QJsonObject{ { QStringLiteral("hashes"), QJsonArray::fromStringList(sha1) }, { QStringLiteral("algorithm"), QStringLiteral("sha1") } })
                                .toJson(QJsonDocument::Compact);
    Discovery::fetchPost(this, QUrl(Discovery::modrinthBase() + QStringLiteral("/version_files")), body, [this, instanceId, done = std::move(done)](const Discovery::Reply& reply) {
        QHash<QString, QStringList> keysOf;
        QStringList all;
        const QJsonObject builds = QJsonDocument::fromJson(reply.body).object();
        for (auto it = builds.begin(); it != builds.end(); ++it) {
            for (const QJsonValue& value : it.value().toObject().value(QLatin1String("dependencies")).toArray()) {
                const QJsonObject one = value.toObject();
                const QString project = one.value(QLatin1String("project_id")).toString();
                if (one.value(QLatin1String("dependency_type")).toString() != QLatin1String("required") || project.isEmpty())
                    continue;
                keysOf[it.key()].append(project);
                if (!all.contains(project))
                    all.append(project);
            }
        }
        if (all.isEmpty())
            return done({});
        whenRead(instanceId, [this, instanceId, keysOf, all, done] {
            nameProjects(all, [this, instanceId, keysOf, done](bool) {
                QHash<QString, QList<Discovery::Require>> out;
                const Content& have = contentFor(instanceId);
                for (auto it = keysOf.cbegin(); it != keysOf.cend(); ++it) {
                    for (const QString& key : it.value()) {
                        // One nobody could name could not be told apart from anything else in the question.
                        if (!installedOf(have, key) && !titleOf(key).isEmpty())
                            out[it.key()].append({ key, titleOf(key) });
                    }
                }
                done(out);
            });
        });
    });
}

QObject* Discover::addForPlay(const QStringList& keys, const QString& instanceId, const QString& title)
{
    QObject* job = installMany(keys, instanceId, title, {});
    if (const auto run = runOf(job))
        markForPlay(run);
    return job;
}

}  // namespace Portal
