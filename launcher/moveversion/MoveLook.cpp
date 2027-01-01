// SPDX-License-Identifier: GPL-3.0-only
#include "MoveLook.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

#include <algorithm>
#include <utility>

#include "discover/DiscoverQuery.h"
#include "updates/KnownFiles.h"
#include "updates/TakeSteps.h"
#include "updates/TargetLook.h"

namespace MoveVersion {

namespace {

// Taking an older build of one mod can bring up another that does not fit it. After so many times it is left at that.
constexpr int ROUNDS = 4;

Discovery::JarBuild jarOf(const Updates::Build& build)
{
    return { build.id, build.number, build.url, build.size, build.hash };
}

}  // namespace

MoveLook::MoveLook(Ask ask, QObject* parent) : QObject(parent), m_ask(std::move(ask))
{
    m_facts.target = m_ask.target;
    m_facts.haves = m_ask.haves;
}

MoveLook::~MoveLook()
{
    m_stop->store(true);
}

void MoveLook::start()
{
    m_look = new Updates::TargetLook(m_ask.haves, m_ask.target, m_ask.channels, this);
    connect(m_look, &Updates::TargetLook::finished, this, [this](const QString& problem) {
        if (!problem.isEmpty()) {
            fail(problem);
            return;
        }
        takeIn();
        downloadsFirst([this] {
            workOut();
            fit();
        });
    });
    m_look->start();
}

void MoveLook::fail(const QString& problem)
{
    m_problem = problem;
    m_settled = true;
    emit changed();
}

void MoveLook::settle()
{
    m_settled = true;
    emit changed();
}

void MoveLook::takeIn()
{
    m_facts.current = m_look->current();
    // A build that was picked because the newest does not fit stays picked.
    if (!m_planned)
        m_facts.newest = m_look->newest();
    for (auto it = m_look->needed().cbegin(); it != m_look->needed().cend(); ++it) {
        if (!m_facts.needed.contains(it.key()))
            m_facts.needed.insert(it.key(), *it);
    }
    for (auto it = m_look->names().cbegin(); it != m_look->names().cend(); ++it)
        m_facts.names.insert(it.key(), { it->title, it->slug });
}

void MoveLook::workOut()
{
    m_plan = work(m_facts);
    m_planned = true;
    emit changed();
}

void MoveLook::downloadsFirst(const std::function<void()>& then)
{
    QList<Discovery::InstallStep> steps;
    QSet<QString> asked;
    const auto byHand = [&](const Updates::Build& build) {
        if (build.valid() && build.browserOnly() && !m_facts.byHandHere.contains(build.id) && !asked.contains(build.id)) {
            asked.insert(build.id);
            steps.append(Updates::stepOf(build, nullptr, build.number, {}, {}));
        }
    };
    for (const Updates::Build& build : std::as_const(m_facts.newest))
        byHand(build);
    for (const Updates::Build& build : std::as_const(m_facts.needed))
        byHand(build);
    if (steps.isEmpty()) {
        then();
        return;
    }
    Discovery::offThread<QStringList>(
        this,
        [steps, from = m_ask.downloads, keep = m_ask.keep] {
            QStringList out;
            const QFileInfoList downloads = Updates::downloadsIn(from);
            for (const Discovery::InstallStep& step : steps) {
                if (Updates::takeOver(step, downloads, keep))
                    out.append(step.version.fileId.toString());
            }
            return out;
        },
        [this, then](const QStringList& found) {
            m_facts.byHandHere.unite(QSet<QString>(found.cbegin(), found.cend()));
            then();
        });
}

void MoveLook::lookInDownloads()
{
    if (!m_planned || !m_settled)
        return;
    const qsizetype before = m_facts.byHandHere.size();
    downloadsFirst([this, before] {
        if (m_facts.byHandHere.size() == before) {
            emit changed();
            return;
        }
        m_settled = false;
        m_rounds = 0;
        workOut();
        fit();
    });
}

// Asks the jars that would go in whether they start beside each other and beside what stays.
void MoveLook::fit()
{
    QList<Discovery::JarPart> parts;
    QStringList keys;
    QStringList gone;
    const auto add = [&](const Updates::Build& build, const QString& title, const QString& replaces, bool dependency) {
        // There is no looking into one that only a browser may fetch.
        if (build.url.isEmpty())
            return;
        Discovery::JarPart part;
        part.title = title;
        part.builds.append(jarOf(build));
        for (const Updates::Build& older : m_older.value(build.key)) {
            if (older.published < build.published && !older.url.isEmpty())
                part.builds.append(jarOf(older));
        }
        part.replaces = replaces;
        part.dependency = dependency;
        parts.append(part);
        keys.append(build.key);
    };
    for (const Item& item : std::as_const(m_plan.items)) {
        if (!item.mod())
            continue;
        if (item.have.disabled || item.goesOff)
            gone.append(item.have.fileName);
        else if (item.replaced())
            add(item.build, item.have.title, item.have.fileName, false);
    }
    for (const Extra& extra : std::as_const(m_plan.extras))
        add(extra.build, extra.title, {}, true);
    if (parts.isEmpty() || m_rounds++ >= ROUNDS) {
        settle();
        return;
    }
    Discovery::offThread<QList<Discovery::JarChoice>>(
        this,
        [parts, gone, facts = m_ask.loader, game = m_ask.game, stop = m_stop] {
            const auto rewritten = Runtime::rewrittenMods(game, facts.loader);
            if (!rewritten)
                return QList<Discovery::JarChoice>(parts.size());
            QList<Runtime::ModFile> have = Runtime::readModFolder(QDir(game).filePath(QStringLiteral("mods")));
            have.removeIf([&gone](const Runtime::ModFile& file) { return !file.on || gone.contains(file.fileName); });
            return Discovery::fittingBuilds(parts, have, facts, *rewritten, [stop](const Discovery::JarBuild& build) { return Discovery::lookAtJar(build, [stop] { return stop->load(); }); });
        },
        [this, keys](const QList<Discovery::JarChoice>& choices) { fitted(keys, choices); });
}

void MoveLook::fitted(const QStringList& keys, const QList<Discovery::JarChoice>& choices)
{
    QStringList stuck;
    QList<Updates::Build> picked;
    QHash<QString, QString> trouble;
    for (qsizetype i = 0; i < choices.size(); i++) {
        const Discovery::JarChoice& choice = choices.at(i);
        const QString& key = keys.at(i);
        const bool extra = m_facts.needed.contains(key);
        QHash<QString, Updates::Build>& from = extra ? m_facts.needed : m_facts.newest;
        if (choice.at > 0) {
            QList<Updates::Build> older;
            for (const Updates::Build& build : m_older.value(key)) {
                if (build.published < from.value(key).published && !build.url.isEmpty())
                    older.append(build);
            }
            if (choice.at <= older.size()) {
                from.insert(key, older.at(choice.at - 1));
                m_facts.notes.insert(key, choice.note);
                picked.append(older.at(choice.at - 1));
            }
        }
        if (!choice.stops)
            continue;
        if (!m_older.contains(key))
            stuck.append(key);
        else
            trouble.insert(key, choice.wanted.isEmpty() ? tr("It does not start beside %1.").arg(choice.other) : tr("It needs %1 %2.").arg(choice.other, choice.wanted));
    }
    if (!stuck.isEmpty()) {
        // Older builds are only looked up for the few that need one.
        olderOf(stuck);
        return;
    }
    bool off = false;
    for (auto it = trouble.cbegin(); it != trouble.cend(); ++it) {
        // One that others stand on takes them all along when it goes. Which of them is right is for the player to say.
        if (isNeeded(m_plan, it.key(), m_ask.target.loader)) {
            m_facts.notes.insert(it.key(), it.value());
        } else if (!m_facts.clashes.contains(it.key())) {
            m_facts.clashes.insert(it.key(), it.value());
            off = true;
        }
    }
    if (!picked.isEmpty()) {
        // An older build may need something the newest did not.
        disconnect(m_look, nullptr, this, nullptr);
        connect(m_look, &Updates::TargetLook::finished, this, [this](const QString& problem) {
            if (!problem.isEmpty()) {
                fail(problem);
                return;
            }
            takeIn();
            downloadsFirst([this] {
                workOut();
                fit();
            });
        });
        m_look->follow(picked);
        return;
    }
    workOut();
    if (off)
        fit();
    else
        settle();
}

void MoveLook::olderOf(const QStringList& keys)
{
    m_pending = static_cast<int>(keys.size());
    const Discovery::VersionScope scope{ m_ask.target.mcVersion, Updates::loadersThatRun(m_ask.target.loader, m_ask.target.mcVersion) };
    for (const QString& key : keys) {
        m_older.insert(key, {});
        const bool flame = Discovery::sourceOfKey(key) == QLatin1String("curseforge");
        const QString raw = Discovery::rawIdOfKey(key);
        const QUrl url = flame ? Discovery::curseforgeFilesUrl(Discovery::curseforgeBase(), raw, scope, 0, 50) : Discovery::modrinthVersionsUrl(Discovery::modrinthBase(), raw, scope);
        Discovery::fetch(this, url, [this, key, flame](const Discovery::Reply& reply) {
            // Without an answer the newest stays, and what is wrong with it is said.
            const QJsonDocument document = QJsonDocument::fromJson(reply.ok ? reply.body : QByteArray());
            QList<Updates::Build> builds;
            for (const QJsonValue& value : flame ? document.object().value(QStringLiteral("data")).toArray() : document.array()) {
                const Updates::Build build = flame ? Updates::flameBuild(value.toObject()) : Updates::modrinthBuild(value.toObject());
                if (build.valid() && build.listed() && Updates::accepts(m_ask.channels, build.channel) && Discovery::versionFits(QStringLiteral("mod"), build.gameVersions, build.loaders, m_ask.target))
                    builds.append(build);
            }
            std::ranges::stable_sort(builds, [](const Updates::Build& a, const Updates::Build& b) { return a.published > b.published; });
            m_older.insert(key, builds);
            if (--m_pending == 0)
                fit();
        });
    }
}

}  // namespace MoveVersion
