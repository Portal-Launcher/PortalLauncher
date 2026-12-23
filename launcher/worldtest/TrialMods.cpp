// SPDX-License-Identifier: GPL-3.0-only
#include "TrialMods.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>

#include <utility>

#include "discover/DiscoverFetch.h"
#include "discover/DiscoverParse.h"
#include "discover/DiscoverQuery.h"
#include "modplatform/helpers/HashUtils.h"
#include "net/ContentCache.h"
#include "store/StoreFiles.h"
#include "updates/UpdateScan.h"

namespace WorldTest {

namespace {

constexpr int DEEP = 4;  // a library of a library of a library

const QString LOOSE = QStringLiteral("file:");

QUrl address(const QString& text)
{
    return QUrl::fromEncoded(text.toUtf8());
}

bool isFlame(const QString& key)
{
    return Discovery::sourceOfKey(key) == QLatin1String("curseforge");
}

QString plainTitle(const QString& fileName)
{
    QString name = QFileInfo(fileName).completeBaseName();
    // "create-1.21.1-6.0.6" -> "create": up to the first part that starts with a number
    const QStringList parts = name.split(QLatin1Char('-'));
    QStringList words;
    for (const QString& part : parts) {
        if (!words.isEmpty() && !part.isEmpty() && part.at(0).isDigit())
            break;
        words.append(part);
    }
    return words.join(QLatin1Char('-'));
}

// What the index speaks for, and the files nobody wrote down, by what is in them.
QList<Updates::Have> lookAt(const QString& folder, const QSet<QString>& only)
{
    QList<Updates::Have> out;
    QSet<QString> known;
    const Updates::Scanned scan = Updates::scanPlaces({ { QStringLiteral("mod"), folder } });
    for (const Updates::Have& have : scan.haves) {
        known.insert(have.fileName);
        if (!have.disabled)
            out.append(have);
    }
    for (const QFileInfo& info : QDir(folder).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files)) {
        if (known.contains(info.fileName()) || (!only.isEmpty() && !only.contains(info.fileName())))
            continue;
        Updates::Have have;
        have.key = LOOSE + info.fileName();
        have.fileName = info.fileName();
        have.hash = StoreFiles::sha1Of(info.filePath());
        have.hashFormat = QStringLiteral("sha1");
        have.title = plainTitle(info.fileName());
        out.append(have);
    }
    return out;
}

// The file with these bytes among what the player downloaded, whatever the browser called it. Taken over by a copy in
// `keep`: the shared store would otherwise make the player's own file its own.
bool takeOver(const Discovery::InstallStep& step, const QFileInfoList& downloads, const QString& keep)
{
    const QString kind = step.version.hashType;
    const QString hash = step.version.hash;
    if (kind.isEmpty() || hash.isEmpty())
        return false;
    if (!ContentCache::find(kind, hash).isEmpty())
        return true;
    const QString mine = QDir(keep).filePath(step.version.fileName);
    const auto right = [&](const QString& path) { return Hashing::hash(path, Hashing::algorithmFromString(kind)).compare(hash, Qt::CaseInsensitive) == 0; };
    if (!QFileInfo(mine).isFile() || !right(mine)) {
        QFile::remove(mine);
        QString found;
        // "create-6.0.6.jar" may be "create-6.0.6 (1).jar" there. The start of the name spares reading everything.
        const QString start = QFileInfo(step.version.fileName).completeBaseName().left(4);
        for (const QFileInfo& file : downloads) {
            if (file.fileName().startsWith(start, Qt::CaseInsensitive) && right(file.filePath())) {
                found = file.filePath();
                break;
            }
        }
        if (found.isEmpty() || !QDir().mkpath(keep) || !StoreFiles::copyInto(found, mine))
            return false;
    }
    ContentCache::store(kind, hash, mine);
    return !ContentCache::find(kind, hash).isEmpty();
}

// Where a person gets it.
QString pageOf(const Discovery::InstallStep& step)
{
    if (step.pack.provider != ModPlatform::ResourceProvider::FLAME)
        return QStringLiteral("https://modrinth.com/mod/%1/version/%2").arg(step.pack.slug, step.version.fileId.toString());
    // Its number in place of its name leads to the project, from where the file is one step.
    bool number = false;
    (void)step.pack.slug.toULongLong(&number);
    return number ? QStringLiteral("https://www.curseforge.com/projects/%1").arg(step.pack.slug)
                  : QStringLiteral("https://www.curseforge.com/minecraft/mc-mods/%1/files/%2").arg(step.pack.slug, step.version.fileId.toString());
}

}  // namespace

TrialMods::TrialMods(QString folder, Discovery::Target target, QStringList channels, QObject* parent)
    : QObject(parent), m_folder(std::move(folder)), m_target(std::move(target)), m_channels(std::move(channels))
{}

QString TrialMods::lost(const QJsonArray& taken, const QString& keep)
{
    for (const QJsonValue& value : taken) {
        const QJsonObject one = value.toObject();
        const QJsonObject raw = one.value(QStringLiteral("raw")).toObject();
        if (one.value(QStringLiteral("site")).toString() != QLatin1String("curseforge") || !Updates::flameBuild(raw).browserOnly())
            continue;
        Discovery::InstallStep step;
        step.version = Discovery::curseforgeVersion(raw).indexed;
        if (!takeOver(step, {}, keep))
            return one.value(QStringLiteral("title")).toString();
    }
    return {};
}

void TrialMods::start()
{
    // Without a loader nothing in the folder is read.
    if (m_target.isVanilla()) {
        QMetaObject::invokeMethod(this, [this] { end({}); }, Qt::QueuedConnection);
        return;
    }
    Discovery::offThread<QList<Updates::Have>>(this, [folder = m_folder, only = m_only] { return lookAt(folder, only); }, [this](const QList<Updates::Have>& haves) {
        if (m_ended)
            return;
        m_haves = haves;
        for (const Updates::Have& have : m_haves)
            m_here.insert(have.key);
        emit progressed(0.1);
        ask();
    });
}

void TrialMods::stop()
{
    m_ended = true;
    if (m_files)
        m_files->abort();
}

void TrialMods::end(const QString& problem)
{
    if (m_ended)
        return;
    m_ended = true;
    emit finished(problem);
}

// One answer of a round. The last one goes on to what comes next.
void TrialMods::part(const Discovery::Reply& reply, const std::function<void(const QByteArray&)>& read)
{
    if (m_ended)
        return;
    if (!reply.ok) {
        end(reply.problem == QLatin1String("offline")       ? tr("There is no connection to the mod sites.")
            : reply.problem == QLatin1String("rateLimited") ? tr("The mod sites ask to be left alone for a while. Try again in a few minutes.")
                                                            : tr("The mod sites do not answer right now."));
        return;
    }
    read(reply.body);
    if (--m_pending == 0)
        m_next();
}

void TrialMods::ask()
{
    // In a pack's copy, its own mods are right as they are.
    QList<Updates::Have> asked;
    for (const Updates::Have& have : std::as_const(m_haves)) {
        if (m_only.isEmpty() || m_only.contains(have.fileName))
            asked.append(have);
    }
    m_haves = asked;
    const QList<Updates::Ask> modrinth = Updates::modrinthAsks(m_haves, m_target, m_channels);
    const QList<Updates::Ask> flame = Updates::flameModAsks(m_haves);
    m_next = [this] {
        QStringList files;
        for (const Updates::Have& have : std::as_const(m_haves)) {
            if (!isFlame(have.key))
                continue;
            files.append(have.versionId);
            if (m_flameNewest.contains(have.key))
                files.append(m_flameNewest.value(have.key));
        }
        const QList<Updates::Ask> asks = Updates::flameFileAsks(files);
        m_next = [this] { settle(); };
        m_pending = static_cast<int>(asks.size());
        if (asks.isEmpty()) {
            settle();
            return;
        }
        for (const Updates::Ask& ask : asks) {
            Discovery::fetchPost(this, address(Discovery::curseforgeBase() + ask.path), ask.body, [this](const Discovery::Reply& reply) {
                part(reply, [this](const QByteArray& body) {
                    for (const Updates::Build& build : Updates::parseFlameFiles(body)) {
                        for (const Updates::Have& have : std::as_const(m_haves)) {
                            if (have.key != build.key)
                                continue;
                            if (build.id == have.versionId)
                                m_current.insert(have.key, build);
                            if (build.id == m_flameNewest.value(have.key))
                                m_newest.insert(have.key, build);
                        }
                    }
                });
            });
        }
    };
    m_pending = static_cast<int>(modrinth.size() + flame.size());
    if (m_pending == 0) {
        m_next();
        return;
    }
    for (const Updates::Ask& ask : modrinth) {
        const bool current = ask.kind == QLatin1String("current");
        Discovery::fetchPost(this, address(Discovery::modrinthBase() + ask.path), ask.body, [this, current](const Discovery::Reply& reply) {
            part(reply, [this, current](const QByteArray& body) {
                const QHash<QString, Updates::Build> found = Updates::parseModrinthByHash(body);
                for (const Updates::Have& have : std::as_const(m_haves)) {
                    if (const auto build = found.constFind(have.hash); build != found.constEnd() && !have.hash.isEmpty())
                        (current ? m_current : m_newest).insert(have.key, *build);
                }
            });
        });
    }
    for (const Updates::Ask& ask : flame) {
        Discovery::fetchPost(this, address(Discovery::curseforgeBase() + ask.path), ask.body, [this](const Discovery::Reply& reply) {
            part(reply, [this](const QByteArray& body) { m_flameNewest.insert(Updates::flameNewest(body, m_target, m_channels)); });
        });
    }
}

void TrialMods::take(const Updates::Build& build, const Updates::Have* instead, const QString& title)
{
    m_here.insert(build.key);
    m_out.titles.insert(build.fileName, title);
    for (const QString& key : build.requiredKeys())
        m_wanted.insert(key);
    QJsonObject raw = build.raw;
    raw.remove(QStringLiteral("changelog"));
    m_out.taken.append(QJsonObject{ { "key", build.key },
                                    { "title", title },
                                    { "old", instead ? instead->fileName : QString() },
                                    { "from", instead ? instead->versionNumber : QString() },
                                    { "file", build.fileName },
                                    { "to", build.number },
                                    { "slug", instead && !instead->slug.isEmpty() ? instead->slug : Discovery::rawIdOfKey(build.key) },
                                    { "origin", instead ? instead->origin : QStringLiteral("added") },
                                    { "site", build.site },
                                    { "raw", raw } });
    Discovery::InstallStep step;
    const bool flame = build.site == QLatin1String("curseforge");
    step.pack.provider = flame ? ModPlatform::ResourceProvider::FLAME : ModPlatform::ResourceProvider::MODRINTH;
    step.pack.addonId = Discovery::rawIdOfKey(build.key);
    step.pack.name = title;
    step.pack.slug = instead && !instead->slug.isEmpty() ? instead->slug : Discovery::rawIdOfKey(build.key);
    step.version = flame ? Discovery::curseforgeVersion(build.raw).indexed : Discovery::modrinthVersion(build.raw).indexed;
    if (build.browserOnly())
        step.version.downloadUrl.clear();
    step.folder = m_folder;
    step.indexDir = QDir(m_folder).filePath(QStringLiteral(".index"));
    step.title = title;
    step.dependency = instead == nullptr;
    step.previousFile = instead ? instead->fileName : QString();
    m_steps.append(step);
    (instead ? m_out.changed : m_out.added)++;
}

void TrialMods::settle()
{
    emit progressed(0.3);
    const QDir folder(m_folder);
    for (const Updates::Have& have : std::as_const(m_haves)) {
        const Updates::Build newest = m_newest.value(have.key);
        const Updates::Build current = m_current.value(have.key);
        const bool loose = have.key.startsWith(LOOSE);
        if (current.valid())
            m_here.insert(current.key);
        m_out.titles.insert(have.fileName, have.title.isEmpty() ? plainTitle(have.fileName) : have.title);
        const QString title = m_out.titles.value(have.fileName);
        if (newest.valid()) {
            if (newest.id == have.versionId || (!newest.hash.isEmpty() && newest.hash == have.hash) || newest.fileName == have.fileName) {
                for (const QString& key : newest.requiredKeys())
                    m_wanted.insert(key);
                continue;
            }
            take(newest, &have, title);
        } else if (loose && !current.valid()) {
            m_out.unsure.append(title);
            continue;
        } else if (current.valid() && Discovery::versionFits(QStringLiteral("mod"), current.gameVersions, current.loaders, m_target)) {
            continue;
        } else {
            m_out.without.append(title);
            m_out.off.append(QJsonObject{ { "file", have.fileName }, { "title", title } });
        }
        // This is the copy: the player's own file is where it was.
        QFile::remove(folder.filePath(have.fileName));
    }
    needs(0);
}

void TrialMods::needs(int depth)
{
    QStringList missing;
    for (const QString& key : std::as_const(m_wanted)) {
        if (!m_here.contains(key))
            missing.append(key);
    }
    m_wanted.clear();
    if (missing.isEmpty() || depth >= DEEP) {
        names();
        return;
    }
    m_pending = static_cast<int>(missing.size());
    m_next = [this, depth] { needs(depth + 1); };
    for (const QString& key : std::as_const(missing)) {
        m_here.insert(key);
        const bool flame = isFlame(key);
        QString url;
        if (flame) {
            url = Discovery::curseforgeBase() + QStringLiteral("/mods/%1/files?pageSize=50&gameVersion=%2").arg(Discovery::rawIdOfKey(key), m_target.mcVersion);
            if (const int loader = Discovery::curseforgeLoaderId(m_target.loader); loader > 0)
                url += QStringLiteral("&modLoaderType=%1").arg(loader);
        } else {
            QStringList loaders{ m_target.loader };
            if (m_target.loader == QLatin1String("quilt"))
                loaders.append(QStringLiteral("fabric"));
            const auto list = [](const QStringList& of) { return QString::fromLatin1(QUrl::toPercentEncoding(QStringLiteral("[\"%1\"]").arg(of.join(QStringLiteral("\",\""))))); };
            url = Discovery::modrinthBase() + QStringLiteral("/project/%1/version?game_versions=%2&loaders=%3").arg(key, list({ Discovery::modrinthGameVersion(m_target.mcVersion) }), list(loaders));
        }
        Discovery::fetch(this, address(url), [this, flame](const Discovery::Reply& reply) {
            part(reply, [this, flame](const QByteArray& body) {
                const QJsonDocument document = QJsonDocument::fromJson(body);
                const QJsonArray list = flame ? document.object().value(QStringLiteral("data")).toArray() : document.array();
                Updates::Build best;
                for (const QJsonValue& value : list) {
                    const Updates::Build build = flame ? Updates::flameBuild(value.toObject()) : Updates::modrinthBuild(value.toObject());
                    if (!build.valid() || !build.listed() || !Updates::accepts(m_channels, build.channel))
                        continue;
                    // Releases before betas, then the newest.
                    if (!best.valid() || (build.channel == QLatin1String("release") && best.channel != QLatin1String("release"))
                        || (build.channel == best.channel && build.published > best.published))
                        best = build;
                }
                if (best.valid())
                    take(best, nullptr, plainTitle(best.fileName));
            });
        });
    }
}

// Files nobody wrote down go by their file's name until Modrinth says what they are called.
void TrialMods::names()
{
    emit progressed(0.4);
    QJsonArray ids;
    for (const Updates::Have& have : std::as_const(m_haves)) {
        if (have.key.startsWith(LOOSE) && m_current.contains(have.key))
            ids.append(m_current.value(have.key).key);
    }
    if (ids.isEmpty()) {
        byHandFirst();
        return;
    }
    const QString url = Discovery::modrinthBase() + QStringLiteral("/projects?ids=") + QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(ids).toJson(QJsonDocument::Compact))));
    Discovery::fetch(this, address(url), [this](const Discovery::Reply& reply) {
        if (m_ended)
            return;
        QHash<QString, QString> called;
        for (const QJsonValue& value : QJsonDocument::fromJson(reply.body).array())
            called.insert(value.toObject().value(QStringLiteral("id")).toString(), value.toObject().value(QStringLiteral("title")).toString());
        for (const Updates::Have& have : std::as_const(m_haves)) {
            const QString better = called.value(m_current.value(have.key).key);
            if (!have.key.startsWith(LOOSE) || better.isEmpty())
                continue;
            const QString old = m_out.titles.value(have.fileName);
            for (QString& title : m_out.titles) {
                if (title == old)
                    title = better;
            }
            for (Discovery::InstallStep& step : m_steps) {
                if (step.title == old)
                    step.title = better;
            }
            for (QJsonArray* list : { &m_out.taken, &m_out.off }) {
                for (QJsonValueRef one : *list) {
                    QJsonObject row = one.toObject();
                    if (row.value(QStringLiteral("title")).toString() != old)
                        continue;
                    row.insert(QStringLiteral("title"), better);
                    one = row;
                }
            }
            m_out.without.replaceInStrings(QRegularExpression(QLatin1Char('^') + QRegularExpression::escape(old) + QLatin1Char('$')), better);
        }
        // Only the names are missing when this did not work.
        byHandFirst();
    });
}

// Not in the copy after all.
void TrialMods::leaveOut(const Discovery::InstallStep& step)
{
    m_out.byHand.append({ step.title, step.previousFile, pageOf(step) });
    if (!step.previousFile.isEmpty())
        m_out.off.append(QJsonObject{ { "file", step.previousFile }, { "title", step.title } });
    (step.previousFile.isEmpty() ? m_out.added : m_out.changed)--;
    for (qsizetype i = m_out.taken.size() - 1; i >= 0; i--) {
        if (m_out.taken.at(i).toObject().value(QStringLiteral("file")).toString() == step.version.fileName)
            m_out.taken.removeAt(i);
    }
}

// Some files only a person may download. What the player has got already is in the downloads.
void TrialMods::byHandFirst()
{
    QList<Discovery::InstallStep> steps;
    for (const Discovery::InstallStep& step : std::as_const(m_steps)) {
        // CurseForge can also refuse a file it gave an address for.
        if (step.version.downloadUrl.isEmpty() || step.pack.provider == ModPlatform::ResourceProvider::FLAME)
            steps.append(step);
    }
    if (steps.isEmpty()) {
        fetch();
        return;
    }
    Discovery::offThread<QSet<QString>>(this,
        [steps, from = m_downloads, keep = m_keep] {
            const QFileInfoList downloads = from.isEmpty() ? QFileInfoList() : QDir(from).entryInfoList({ QStringLiteral("*.jar") }, QDir::Files | QDir::Readable, QDir::Time);
            QSet<QString> found;
            for (const Discovery::InstallStep& step : steps) {
                if (takeOver(step, downloads, keep))
                    found.insert(step.version.fileName);
            }
            return found;
        },
        [this](const QSet<QString>& found) {
            if (m_ended)
                return;
            for (qsizetype i = m_steps.size() - 1; i >= 0; i--) {
                const Discovery::InstallStep step = m_steps.at(i);
                if (!step.version.downloadUrl.isEmpty() || found.contains(step.version.fileName))
                    continue;
                leaveOut(step);
                m_steps.removeAt(i);
            }
            fetch();
        });
}

void TrialMods::fetch()
{
    if (m_steps.isEmpty()) {
        end({});
        return;
    }
    auto* files = new Discovery::FilesTask(m_steps, m_target.mcVersion, m_target.loader);
    m_files.reset(files);
    connect(files, &Task::progress, this, [this](qint64 current, qint64 total) {
        if (total > 0)
            emit progressed(0.4 + 0.6 * static_cast<double>(current) / static_cast<double>(total));
    });
    connect(files, &Task::succeeded, this, [this] { end({}); });
    connect(files, &Task::failed, this, [this, files](const QString& reason) {
        // An author can keep a file away from launchers. That is for a person to fetch, and no failure.
        for (const Discovery::FilesTask::Failure& failure : files->failures()) {
            if (failure.step < 0 || (failure.status != 403 && failure.status != 404)) {
                end(reason);
                return;
            }
            leaveOut(files->steps().at(failure.step));
        }
        end(files->failures().isEmpty() ? reason : QString());
    });
    files->start();
}

}  // namespace WorldTest
