// SPDX-License-Identifier: GPL-3.0-only
// Telling which project a file with no record is, from its bytes. A file put in by hand (or by a
// launcher that keeps no records) can still be a Modrinth project, and Modrinth says which when
// asked by hash. Nothing is written down beside the file: this only lets the row be starred.
#include "InstanceContent.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QtConcurrentRun>

#include "UpdatesBackend.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverMatch.h"

namespace Portal {

QString ContentItem::favoriteKey() const
{
    if (!m_d.source.isEmpty() && !m_d.project.isEmpty())
        return Discovery::projectKey(m_d.source, m_d.project);
    if (!m_d.lookedUp.isEmpty())
        return Discovery::projectKey(QStringLiteral("modrinth"), m_d.lookedUp);
    return {};
}

void InstanceContent::probeProjects()
{
    // A scripted run with nothing standing in for the site asks nobody.
    if (m_loading || UpdatesBackend::scriptedWithoutStandIn())
        return;
    QHash<QString, QString> wanted;  // path -> what it was asked as
    for (const ContentItem* item : std::as_const(m_all)) {
        if (!item->source().isEmpty())
            continue;
        const QFileInfo info(item->filePath());
        if (!info.isFile())
            continue;
        const QString asked = info.absoluteFilePath() + QLatin1Char('|') + QString::number(info.size()) + QLatin1Char('|') +
                              QString::number(info.lastModified().toMSecsSinceEpoch());
        if (m_projectAsked.contains(asked))
            continue;
        m_projectAsked.insert(asked);
        wanted.insert(info.absoluteFilePath(), asked);
    }
    if (wanted.isEmpty())
        return;

    QPointer<InstanceContent> self(this);
    (void)QtConcurrent::run([self, wanted] {
        QHash<QString, QString> byHash;  // sha1 -> path
        for (auto it = wanted.cbegin(); it != wanted.cend(); ++it) {
            QFile file(it.key());
            QCryptographicHash hash(QCryptographicHash::Sha1);
            if (file.open(QIODevice::ReadOnly) && hash.addData(&file))
                byHash.insert(QString::fromLatin1(hash.result().toHex()), it.key());
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, wanted, byHash] {
                if (!self || byHash.isEmpty())
                    return;
                // A hundred at a time, as the update check asks.
                const QStringList hashes = byHash.keys();
                for (qsizetype from = 0; from < hashes.size(); from += 100) {
                    const QStringList part = hashes.mid(from, 100);
                    QJsonArray values;
                    for (const QString& h : part)
                        values.append(h);
                    const QByteArray body = QJsonDocument(QJsonObject{ { "hashes", values }, { "algorithm", "sha1" } }).toJson(QJsonDocument::Compact);
                    Discovery::fetchPost(self, QUrl(Discovery::modrinthBase() + QStringLiteral("/version_files")), body,
                                         [self, wanted, byHash, part](const Discovery::Reply& reply) {
                                             if (!self)
                                                 return;
                                             if (!reply.ok) {
                                                 // Offline, or the site said no: asked again the next time the list is read whole.
                                                 for (const QString& h : part)
                                                     self->m_projectAsked.remove(wanted.value(byHash.value(h)));
                                                 return;
                                             }
                                             const QJsonObject versions = QJsonDocument::fromJson(reply.body).object();
                                             bool found = false;
                                             for (auto it = versions.begin(); it != versions.end(); ++it) {
                                                 const QString path = byHash.value(it.key());
                                                 const QString project = it.value().toObject().value(QStringLiteral("project_id")).toString();
                                                 if (path.isEmpty() || project.isEmpty())
                                                     continue;
                                                 self->m_lookedUp.insert(path, project);
                                                 found = true;
                                             }
                                             if (!found)
                                                 return;
                                             self->m_everything = true;
                                             self->scheduleSync();
                                         });
                }
            },
            Qt::QueuedConnection);
    });
}

}  // namespace Portal
