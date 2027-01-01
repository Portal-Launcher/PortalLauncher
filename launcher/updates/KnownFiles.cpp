// SPDX-License-Identifier: GPL-3.0-only
#include "KnownFiles.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <utility>

#include "modplatform/helpers/HashUtils.h"
#include "store/StoreFiles.h"

namespace Updates {

namespace {

const QString STRANGER = QStringLiteral("file:");
const QString OFF = QStringLiteral(".disabled");

struct Seen {
    QList<Have> haves;
    QHash<QString, QString> prints;
};

QString withoutOff(QString name)
{
    if (name.endsWith(OFF, Qt::CaseInsensitive))
        name.chop(OFF.size());
    return name;
}

Seen lookAt(const QList<Place>& places, const QSet<QString>& only)
{
    Seen out;
    for (const Place& place : places) {
        const Scanned scan = scanPlaces({ place });
        QSet<QString> known;
        for (const Have& have : scan.haves)
            known.insert(have.fileName);
        out.haves += scan.haves;
        const bool mods = place.type == QLatin1String("mod");
        const QString ending = mods ? QStringLiteral(".jar") : QStringLiteral(".zip");
        for (const QFileInfo& info : QDir(place.path).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            const QString name = withoutOff(info.fileName());
            // A pack can also be a folder. A mod cannot, and a folder among the mods is a mod's own business.
            const bool fits = info.isDir() ? !mods && !name.startsWith(QLatin1Char('.')) && QFileInfo::exists(QDir(info.filePath()).filePath(place.type == QLatin1String("shader") ? QStringLiteral("shaders") : QStringLiteral("pack.mcmeta")))
                                           : name.endsWith(ending, Qt::CaseInsensitive);
            if (!fits || known.contains(name) || (!only.isEmpty() && !only.contains(name)))
                continue;
            Have have;
            have.key = STRANGER + place.type + QLatin1Char('/') + name;
            have.fileName = name;
            have.type = place.type;
            have.title = info.isDir() ? name : KnownFiles::plainTitle(name);
            have.disabled = info.fileName() != name;
            if (info.isFile()) {
                have.hash = StoreFiles::sha1Of(info.filePath());
                have.hashFormat = QStringLiteral("sha1");
                out.prints.insert(have.key, Hashing::hash(info.filePath(), Hashing::Algorithm::Murmur2));
            }
            out.haves.append(have);
        }
    }
    return out;
}

QUrl address(const QString& text)
{
    return QUrl::fromEncoded(text.toUtf8());
}

QByteArray json(const QJsonObject& object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

}  // namespace

KnownFiles::KnownFiles(QList<Place> places, QObject* parent) : QObject(parent), m_places(std::move(places)) {}

bool KnownFiles::stranger(const QString& key)
{
    return key.startsWith(STRANGER);
}

QString KnownFiles::plainTitle(const QString& fileName)
{
    // Up to the first part that starts with a number.
    const QStringList parts = QFileInfo(withoutOff(fileName)).completeBaseName().split(QLatin1Char('-'));
    QStringList words;
    for (const QString& part : parts) {
        if (!words.isEmpty() && !part.isEmpty() && part.at(0).isDigit())
            break;
        words.append(part);
    }
    return words.join(QLatin1Char('-'));
}

void KnownFiles::start()
{
    Discovery::offThread<Seen>(this, [places = m_places, only = m_only] { return lookAt(places, only); }, [this](const Seen& seen) {
        m_haves = seen.haves;
        m_prints = seen.prints;
        ask();
    });
}

void KnownFiles::end(const QString& problem)
{
    if (m_ended)
        return;
    m_ended = true;
    emit finished(problem);
}

void KnownFiles::part(const Discovery::Reply& reply, const std::function<void(const QByteArray&)>& read)
{
    if (m_ended)
        return;
    if (!reply.ok) {
        end(reply.problem.isEmpty() ? QStringLiteral("failed") : reply.problem);
        return;
    }
    read(reply.body);
    if (--m_pending == 0)
        m_next();
}

void KnownFiles::ask()
{
    QStringList hashes;
    for (const Have& have : std::as_const(m_haves)) {
        if (stranger(have.key) && !have.hash.isEmpty() && !hashes.contains(have.hash))
            hashes.append(have.hash);
    }
    if (hashes.isEmpty()) {
        end({});
        return;
    }
    m_next = [this] { askFlame(); };
    for (qsizetype at = 0; at < hashes.size(); at += kBatch)
        m_pending++;
    for (qsizetype at = 0; at < hashes.size(); at += kBatch) {
        const QByteArray body = json({ { "hashes", QJsonArray::fromStringList(hashes.mid(at, kBatch)) }, { "algorithm", "sha1" } });
        Discovery::fetchPost(this, address(Discovery::modrinthBase() + QStringLiteral("/version_files")), body, [this](const Discovery::Reply& reply) {
            part(reply, [this](const QByteArray& answer) {
                const QHash<QString, Build> found = parseModrinthByHash(answer);
                for (Have& have : m_haves) {
                    const Build build = stranger(have.key) ? found.value(have.hash) : Build();
                    if (!build.valid())
                        continue;
                    m_prints.remove(have.key);
                    have.key = build.key;
                    have.versionId = build.id;
                    have.versionNumber = build.number;
                    m_found.insert(have.key);
                }
            });
        });
    }
}

void KnownFiles::askFlame()
{
    QList<qint64> prints;
    for (const QString& print : std::as_const(m_prints)) {
        if (const qint64 number = print.toLongLong(); number > 0 && !prints.contains(number))
            prints.append(number);
    }
    if (prints.isEmpty()) {
        name();
        return;
    }
    m_next = [this] { name(); };
    for (qsizetype at = 0; at < prints.size(); at += kBatch)
        m_pending++;
    for (qsizetype at = 0; at < prints.size(); at += kBatch) {
        QJsonArray list;
        for (const qint64 print : prints.mid(at, kBatch))
            list.append(static_cast<double>(print));
        Discovery::fetchPost(this, address(Discovery::curseforgeBase() + QStringLiteral("/fingerprints")), json({ { "fingerprints", list } }), [this](const Discovery::Reply& reply) {
            part(reply, [this](const QByteArray& answer) {
                const QJsonArray matches = QJsonDocument::fromJson(answer).object().value(QStringLiteral("data")).toObject().value(QStringLiteral("exactMatches")).toArray();
                for (const QJsonValue& match : matches) {
                    const QJsonObject file = match.toObject().value(QStringLiteral("file")).toObject();
                    const Build build = flameBuild(file);
                    if (!build.valid())
                        continue;
                    const QString print = QString::number(file.value(QStringLiteral("fileFingerprint")).toInteger());
                    for (Have& have : m_haves) {
                        if (!stranger(have.key) || m_prints.value(have.key) != print)
                            continue;
                        have.key = build.key;
                        have.versionId = build.id;
                        have.versionNumber = build.number;
                        m_found.insert(have.key);
                    }
                }
            });
        });
    }
}

void KnownFiles::name()
{
    QStringList modrinth;
    QList<Have> flame;
    for (const QString& key : std::as_const(m_found)) {
        Have have;
        have.key = key;
        if (Discovery::sourceOfKey(key) == QLatin1String("curseforge"))
            flame.append(have);
        else
            modrinth.append(key);
    }
    const auto call = [this](const QString& key, const QString& title, const QString& slug) {
        for (Have& have : m_haves) {
            if (have.key != key || !m_found.contains(key))
                continue;
            if (!title.isEmpty())
                have.title = title;
            if (have.slug.isEmpty())
                have.slug = slug;
        }
    };
    const QList<Ask> asks = flameModAsks(flame);
    m_next = [this] { end({}); };
    m_pending = static_cast<int>(asks.size());
    for (qsizetype at = 0; at < modrinth.size(); at += kBatch)
        m_pending++;
    if (m_pending == 0) {
        end({});
        return;
    }
    // Only the names are missing when one of these does not work.
    const auto read = [this](const Discovery::Reply& reply, const std::function<void(const QJsonDocument&)>& take) {
        if (m_ended)
            return;
        if (reply.ok)
            take(QJsonDocument::fromJson(reply.body));
        if (--m_pending == 0)
            m_next();
    };
    for (qsizetype at = 0; at < modrinth.size(); at += kBatch) {
        Discovery::fetch(this, address(Discovery::modrinthBase() + QStringLiteral("/projects?ids=") + Discovery::idList(modrinth.mid(at, kBatch))), [read, call](const Discovery::Reply& reply) {
            read(reply, [&call](const QJsonDocument& document) {
                for (const QJsonValue& value : document.array()) {
                    const QJsonObject project = value.toObject();
                    call(project.value(QStringLiteral("id")).toString(), project.value(QStringLiteral("title")).toString(), project.value(QStringLiteral("slug")).toString());
                }
            });
        });
    }
    for (const Ask& ask : asks) {
        Discovery::fetchPost(this, address(Discovery::curseforgeBase() + ask.path), ask.body, [read, call](const Discovery::Reply& reply) {
            read(reply, [&call](const QJsonDocument& document) {
                for (const QJsonValue& value : document.object().value(QStringLiteral("data")).toArray()) {
                    const QJsonObject mod = value.toObject();
                    call(Discovery::projectKey(QStringLiteral("curseforge"), QString::number(mod.value(QStringLiteral("id")).toInteger())), mod.value(QStringLiteral("name")).toString(),
                         mod.value(QStringLiteral("slug")).toString());
                }
            });
        });
    }
}

}  // namespace Updates
