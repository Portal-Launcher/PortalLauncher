// SPDX-License-Identifier: GPL-3.0-only
#include "TrialMods.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>

#include <utility>

#include "discover/DiscoverFetch.h"
#include "discover/DiscoverParse.h"
#include "updates/KnownFiles.h"
#include "updates/TakeSteps.h"
#include "updates/TargetLook.h"

namespace WorldTest {

namespace {

QString wordsFor(const QString& problem)
{
    return problem == QLatin1String("offline")       ? TrialMods::tr("There is no connection to the mod sites.")
           : problem == QLatin1String("rateLimited") ? TrialMods::tr("The mod sites ask to be left alone for a while. Try again in a few minutes.")
                                                     : TrialMods::tr("The mod sites do not answer right now.");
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
        if (!Updates::takeOver(step, {}, keep))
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
    auto* known = new Updates::KnownFiles({ { QStringLiteral("mod"), m_folder } }, this);
    known->setOnly(m_only);
    connect(known, &Updates::KnownFiles::finished, this, [this, known](const QString& problem) {
        if (m_ended)
            return;
        if (!problem.isEmpty()) {
            end(wordsFor(problem));
            return;
        }
        // In a pack's copy, its own mods are right as they are.
        for (const Updates::Have& have : known->haves()) {
            if (have.disabled)
                continue;
            m_here.insert(have.key);
            if (m_only.isEmpty() || m_only.contains(have.fileName))
                m_haves.append(have);
        }
        emit progressed(0.1);
        ask();
    });
    known->start();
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

void TrialMods::ask()
{
    m_look = new Updates::TargetLook(m_haves, m_target, m_channels, this);
    m_look->setHere(m_here);
    connect(m_look, &Updates::TargetLook::finished, this, [this](const QString& problem) {
        if (m_ended)
            return;
        if (problem.isEmpty())
            settle();
        else
            end(wordsFor(problem));
    });
    m_look->start();
}

void TrialMods::take(const Updates::Build& build, const Updates::Have* instead, const QString& title, const QString& slug)
{
    m_out.titles.insert(build.fileName, title);
    QJsonObject raw = build.raw;
    raw.remove(QStringLiteral("changelog"));
    m_out.taken.append(QJsonObject{ { "key", build.key },
                                    { "title", title },
                                    { "old", instead ? instead->fileName : QString() },
                                    { "from", instead ? instead->versionNumber : QString() },
                                    { "file", build.fileName },
                                    { "to", build.number },
                                    { "slug", slug.isEmpty() ? Discovery::rawIdOfKey(build.key) : slug },
                                    { "origin", instead ? instead->origin : QStringLiteral("added") },
                                    { "site", build.site },
                                    { "raw", raw } });
    m_steps.append(Updates::stepOf(build, instead, title, slug, m_folder));
    (instead ? m_out.changed : m_out.added)++;
}

void TrialMods::settle()
{
    emit progressed(0.3);
    const QDir folder(m_folder);
    for (const Updates::Have& have : std::as_const(m_haves)) {
        const Updates::Build newest = m_look->newest().value(have.key);
        const Updates::Build current = m_look->current().value(have.key);
        const bool loose = Updates::KnownFiles::stranger(have.key);
        m_out.titles.insert(have.fileName, have.title.isEmpty() ? Updates::KnownFiles::plainTitle(have.fileName) : have.title);
        const QString title = m_out.titles.value(have.fileName);
        if (newest.valid()) {
            if (newest.id == have.versionId || (!newest.hash.isEmpty() && newest.hash == have.hash) || newest.fileName == have.fileName)
                continue;
            take(newest, &have, title, have.slug);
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
    for (const Updates::Build& build : m_look->needed()) {
        const Updates::TargetLook::Name name = m_look->names().value(build.key);
        take(build, nullptr, name.title.isEmpty() ? Updates::KnownFiles::plainTitle(build.fileName) : name.title, name.slug);
    }
    emit progressed(0.4);
    byHandFirst();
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
            const QFileInfoList downloads = Updates::downloadsIn(from);
            QSet<QString> found;
            for (const Discovery::InstallStep& step : steps) {
                if (Updates::takeOver(step, downloads, keep))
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
