// SPDX-License-Identifier: GPL-3.0-only
#include "PackCrew.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <QtConcurrentRun>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <memory>
#include <utility>

#include "Application.h"
#include "DiscoverBackend.h"
#include "DiscoverJob.h"
#include "FriendsBackend.h"
#include "FriendsManifest.h"
#include "FriendsSharing.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "NoticesBackend.h"
#include "PlayMods.h"
#include "ShellApp.h"
#include "ShellCatalog.h"
#include "ShellLibrary.h"
#include "ShellWindow.h"
#include "StringUtils.h"
#include "meta/Index.h"
#include "meta/VersionList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "modplatform/modrinth/shared/ModrinthSharedAttachment.h"
#include "portalaccount/Account.h"
#include "portalaccount/Service.h"
#include "portalaccount/Worlds.h"
#include "portalsocial/HelpNotes.h"
#include "portalsocial/PackLive.h"
#include "portalsocial/PlayerLog.h"

namespace Portal {

using namespace PortalSocial;
using ModrinthShared::Attachment;
using PortalAccount::Reply;
using PortalAccount::Service;

namespace {

// So many of the last versions the window lists; the service keeps more.
constexpr int kHistory = 40;
// What the service takes in one call.
constexpr int kAtOnce = 100;
constexpr qint64 kBiggestNote = 4 * 1024 * 1024;

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

QString newWord()
{
    return QUuid::createUuid().toString(QUuid::Id128) + QUuid::createUuid().toString(QUuid::Id128).left(8);
}

// An id from the service becomes part of an address, so it is only ever letters and digits.
bool isWord(const QString& text)
{
    static const QRegularExpression word(QStringLiteral("^[A-Za-z0-9_-]{4,64}$"));
    return word.match(text).hasMatch();
}

QJsonObject nowJson(const PackNow& now)
{
    QJsonArray files;
    for (const SnapshotFile& file : now.files)
        files.append(QJsonObject{ { str("rel"), file.rel }, { str("sha1"), file.sha1 }, { str("source"), file.source }, { str("project"), file.projectId } });
    return { { str("files"), files }, { str("loader"), now.loader }, { str("loaderVersion"), now.loaderVersion } };
}

PackNow readNow(const QJsonObject& from)
{
    PackNow out;
    out.loader = from.value(str("loader")).toString();
    out.loaderVersion = from.value(str("loaderVersion")).toString();
    for (const QJsonValue& one : from.value(str("files")).toArray()) {
        const QJsonObject file = one.toObject();
        SnapshotFile next;
        next.rel = file.value(str("rel")).toString();
        next.sha1 = file.value(str("sha1")).toString();
        next.source = file.value(str("source")).toString();
        next.projectId = file.value(str("project")).toString();
        out.files.append(next);
    }
    return out;
}

// Where a change is in the list of a pack.
QString placeOf(int set, int index)
{
    return QString::number(set) + QLatin1Char('.') + QString::number(index);
}

// Which changes of friends are in the files of an instance.
QStringList laidIn(const QString& root)
{
    const auto shared = Attachment::load(root);
    return shared ? liveMark(shared->live).split(QLatin1Char(' '), Qt::SkipEmptyParts) : QStringList();
}

QString fileName(const QString& rel)
{
    return rel.section(QLatin1Char('/'), -1);
}

const SnapshotFile* fileOf(const QString& project, const PackNow& now)
{
    const auto it = std::find_if(now.files.cbegin(), now.files.cend(), [&](const SnapshotFile& file) { return file.projectId == project; });
    return it == now.files.cend() ? nullptr : &*it;
}

}  // namespace

PackCrew* PackCrew::of(Window* window)
{
    if (!window || !window->library() || !window->app())
        return nullptr;
    if (auto* there = window->findChild<PackCrew*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new PackCrew(window, window->library(), window->app());
}

PackCrew::PackCrew(Window* window, Library* library, App* app) : QObject(window), m_window(window), m_library(library), m_app(app)
{
    connect(library, &Library::created, this, [this](QObject* made) { finishTry(qobject_cast<InstanceItem*>(made)); });
    connect(library, &Library::createFailed, this, [this](const QString& reason) {
        if (const auto trying = std::exchange(m_trying, std::nullopt))
            emit told(trying->share, str("test"), reason);
    });
    connect(library, &Library::changed, this, [this] { m_tests.clear(); });
    if (Sharing* packs = sharing()) {
        connect(packs, &Sharing::sentOut, this, [this](const QString& share, int version, bool beforeKnown, const PackNow& before, const PackNow& after) {
            // Being read off the two versions already.
            if (!m_noting.contains(share + QLatin1Char(' ') + QString::number(version)))
                sent(share, version, beforeKnown, before, after);
        });
        connect(packs, &Sharing::pushEnded, this, [this](const QString& share, bool went) {
            if (m_work.phase != QLatin1String("sending") || m_work.share != share)
                return;
            if (went) {
                finished();
            } else {
                // Its card says what has not gone out, once the push let go of it.
                QMetaObject::invokeMethod(sharing(), &Sharing::refresh, Qt::QueuedConnection);
                stop(tr("The changes are in your own instance, but the new version wasn't sent. Your friends still have the previous one."), true);
            }
        });
    }
    if (!Service::available())
        return;
    Service* service = Service::get();
    connect(service, &Service::stateChanged, this, [this] {
        if (Service::get()->signedIn())
            return;
        m_asked = false;
        m_said.clear();
        m_offered = false;
        m_packs.clear();
        ++m_revision;
        emit changed();
    });
    // The line says which packs changed while it is up. After a gap in it, everything is asked for once.
    connect(service, &Service::lineChanged, this, [this] {
        if (!Service::get()->online()) {
            m_asked = false;
            return;
        }
        // A service without packs is not asked about them, and nothing here speaks of them.
        if (const bool offered = available(); offered != m_offered) {
            m_offered = offered;
            if (!offered)
                m_packs.clear();
            ++m_revision;
            emit changed();
        }
        if (!m_asked)
            refresh();
    });
    connect(service, &Service::heard, this, [this](const QJsonObject& message) {
        const QString kind = message.value(str("t")).toString();
        const QString id = message.value(str("id")).toString();
        if (kind == QLatin1String("pack")) {
            const auto known = m_packs.constFind(id);
            if (known == m_packs.cend())
                refresh();
            else if (!known->read || known->rev != message.value(str("rev")).toInt())
                lookAt(id);
        } else if (kind == QLatin1String("pack.gone")) {
            forget(id);
        } else if (kind == QLatin1String("help")) {
            refresh();
        }
    });
    if (NoticeCentre* centre = NoticeCentre::get()) {
        connect(centre, &NoticeCentre::acted, this, [this](const QString& action, const QString&) {
            static const QString show = QStringLiteral("crew.show:");
            static const QString more = QStringLiteral("crew.bring:");
            if (!mine() || !available())
                return;
            if (action.startsWith(show))
                emit showWanted(action.mid(show.size()));
            else if (action.startsWith(more))
                emit newsWanted(action.mid(more.size()));
        });
    }
    m_offered = available();
    if (service->online())
        refresh();
}

bool PackCrew::mine() const
{
    return m_window && (!Window::active() || Window::active() == m_window);
}

bool PackCrew::available() const
{
    return m_lab || (Service::available() && Service::get()->signedIn() && Service::get()->looksAfterPacks());
}

Sharing* PackCrew::sharing() const
{
    return Sharing::forWindow(m_window);
}

SharedPack* PackCrew::pack(const QString& share) const
{
    Sharing* packs = sharing();
    return packs ? qobject_cast<SharedPack*>(packs->byId(share)) : nullptr;
}

QString PackCrew::rootOf(const QString& instanceId) const
{
    BaseInstance* instance = instanceId.isEmpty() ? nullptr : APPLICATION->instances()->getInstanceById(instanceId);
    return instance ? instance->instanceRoot() : QString();
}

// ---------------------------------------------------------------------------
// What the service knows

void PackCrew::call(const QByteArray& verb, const QString& path, const QJsonObject& body, const QString& share, const QString& what, const std::function<void()>& then)
{
    if (!available()) {
        emit told(share, what, Service::available() && Service::get()->signedIn() ? tr("Portal could not be reached. Try again in a moment.") : tr("Sign in to Portal first."));
        return;
    }
    Service::get()->call(this, verb, path, body, [this, share, what, then, key = body.value(str("key")).toString()](const Reply& reply) {
        answeredFor(key, reply);
        if (!reply.ok) {
            emit told(share, what, !reply.message.isEmpty() ? reply.message : tr("Portal could not be reached. Try again in a moment."));
            return;
        }
        if (then)
            then();
        emit told(share, what, {});
    });
}

// The word one call is known by. As long as nobody knows whether it arrived, the same thing sent once more has the same
// word, and Portal keeps it once. Sent again after an answer it is a new one.
QString PackCrew::keyFor(const QString& list, const QJsonObject& what)
{
    const QByteArray text = list.toLatin1() + QJsonDocument(what).toJson(QJsonDocument::Compact);
    QString& key = m_said[text];
    if (key.isEmpty())
        key = newWord();
    return key;
}

void PackCrew::answeredFor(const QString& key, const Reply& reply)
{
    if (reply.ok || (reply.status >= 400 && reply.status < 500))
        m_said.removeIf([&](const auto& it) { return it.value() == key; });
}

void PackCrew::refresh()
{
    if (!available())
        return;
    m_asked = true;
    Service::get()->call(this, "GET", str("/packs"), {}, [this](const Reply& reply) {
        if (reply.ok)
            readList(reply.body);
        else
            m_asked = false;
    });
}

void PackCrew::readList(const QJsonObject& body)
{
    QStringList there;
    for (const QJsonValue& one : body.value(str("packs")).toArray()) {
        const QJsonObject from = one.toObject();
        const QString id = from.value(str("id")).toString();
        const QString share = from.value(str("share")).toString();
        if (!isWord(id) || !isWord(share))
            continue;
        there.append(id);
        Pack& pack = m_packs[id];
        const bool same = pack.read && pack.rev == from.value(str("rev")).toInt();
        pack.id = id;
        pack.share = share;
        pack.name = from.value(str("name")).toString();
        pack.mine = from.value(str("mine")).toBool();
        pack.inside = true;
        pack.ownerId = from.value(str("owner")).toObject().value(str("id")).toString();
        pack.ownerName = from.value(str("owner")).toObject().value(str("name")).toString();
        if (!same)
            lookAt(id);
    }
    // A test version somebody only plays: its list is not among those, and is asked for by itself.
    for (const InstanceItem* item : m_library->instances()) {
        if (const Note& note = noteOf(item->instanceId()); isWord(note.list) && !there.contains(note.list))
            lookAt(note.list);
    }
    // Those only looked at, as somebody who plays the pack, are not in that list and stay.
    const QStringList known = m_packs.keys();
    for (const QString& id : known) {
        if (m_packs.value(id).inside && !there.contains(id))
            forget(id);
    }
    ++m_revision;
    emit changed();
    emit lettersRead(body.value(str("help")).toArray());
}

void PackCrew::lookAt(const QString& list)
{
    if (!available() || !isWord(list))
        return;
    Service::get()->call(this, "GET", str("/packs/") + list, {}, [this, list](const Reply& reply) {
        if (reply.ok)
            read(list, reply.body);
        else if (reply.status == 404)
            forget(list);
    });
}

void PackCrew::read(const QString& list, const QJsonObject& body)
{
    Pack pack;
    pack.id = list;
    pack.share = body.value(str("share")).toString();
    if (!isWord(pack.share))
        return;
    pack.name = body.value(str("name")).toString();
    pack.rev = body.value(str("rev")).toInt();
    pack.mine = body.value(str("mine")).toBool();
    pack.inside = body.value(str("inside")).toBool();
    pack.change = body.value(str("change")).toBool();
    pack.ownerId = body.value(str("owner")).toObject().value(str("id")).toString();
    pack.ownerName = body.value(str("owner")).toObject().value(str("name")).toString();
    pack.read = true;
    const QString me = Service::get()->id();
    for (const QJsonValue& one : body.value(str("people")).toArray()) {
        const QJsonObject from = one.toObject();
        const QString id = from.value(str("id")).toString();
        pack.people.append(QVariantMap{ { str("id"), id }, { str("name"), from.value(str("name")).toString() }, { str("uuid"), dashedUuid(id) }, { str("me"), id == me }, { str("friend"), from.value(str("friend")).toBool() }, { str("change"), from.value(str("change")).toBool() } });
    }
    for (const QJsonValue& one : body.value(str("tests")).toArray()) {
        const QJsonObject from = one.toObject();
        Test test;
        test.id = from.value(str("id")).toString();
        test.name = from.value(str("name")).toString();
        test.at = from.value(str("at")).toDouble();
        test.base = from.value(str("base")).toInt();
        test.who = from.value(str("who")).toString();
        test.by = from.value(str("by")).toString();
        for (const QJsonValue& id : from.value(str("only")).toArray())
            test.only.append(id.toString());
        if (isWord(test.id))
            pack.tests.append(test);
    }
    QList<PackChange> all;
    for (const QJsonValue& one : body.value(str("sets")).toArray()) {
        const QJsonObject from = one.toObject();
        Set set;
        set.n = from.value(str("n")).toInt();
        set.at = from.value(str("at")).toDouble();
        set.why = from.value(str("why")).toString();
        set.back = from.value(str("back")).toInt();
        set.test = from.value(str("test")).toString();
        set.who = from.value(str("who")).toString();
        set.by = from.value(str("by")).toString();
        set.version = from.value(str("version")).toInt();
        set.direct = from.value(str("direct")).toBool();
        // It did arrive. Wanted once more, it is a new one.
        if (const QString key = from.value(str("key")).toString(); !key.isEmpty())
            m_said.removeIf([&](const auto& it) { return it.value() == key; });
        const QJsonArray items = from.value(str("items")).toArray();
        for (int i = 0; i < items.size(); i++) {
            if (const auto change = PackChange::read(items.at(i).toObject())) {
                set.items.append({ i, *change });
                all.append(*change);
            }
        }
        if (set.n > 0 && !set.items.isEmpty())
            pack.sets.append(set);
    }
    m_packs.insert(list, pack);
    learn(all);
    announce(pack);
    ++m_revision;
    emit changed();
    if (const SharedPack* shared = pack.mine ? this->pack(pack.share) : nullptr) {
        const int version = shared->version();
        const auto note = Attachment::load(rootOf(shared->instanceId()));
        if (note && note->crewSent == list && std::none_of(pack.sets.cbegin(), pack.sets.cend(), [&](const Set& set) { return set.version == version; }))
            noteVersion(pack.share, version);
    }
}

void PackCrew::forget(const QString& list)
{
    if (!m_packs.remove(list))
        return;
    NoticeCentre::settleAll(str("crew.") + list + QLatin1Char('.'));
    ++m_revision;
    emit changed();
}

const PackCrew::Pack* PackCrew::packOf(const QString& share) const
{
    const SharedPack* shared = pack(share);
    if (!shared)
        return nullptr;
    QList<PortalSocial::ListHere> lists;
    for (const Pack& one : m_packs)
        lists.append({ one.id, one.share, one.mine });
    const auto it = m_packs.constFind(PortalSocial::listOf(lists, share, shared->role() == QLatin1String("owner"), shared->crew()));
    return it == m_packs.cend() ? nullptr : &*it;
}

void PackCrew::withList(const QString& share, const QString& what, const std::function<void(const QString& list)>& then)
{
    if (const Pack* known = packOf(share))
        return then(known->id);
    SharedPack* shared = pack(share);
    const QString root = shared ? rootOf(shared->instanceId()) : QString();
    if (root.isEmpty() || shared->role() != QLatin1String("owner")) {
        emit told(share, what, tr("Only the pack's owner can start this."));
        return;
    }
    if (!available()) {
        emit told(share, what, Service::available() && Service::get()->signedIn() ? tr("Portal could not be reached. Try again in a moment.") : tr("Sign in to Portal first."));
        return;
    }
    const auto note = Attachment::load(root);
    // The same id again after an answer that got lost.
    const QString wanted = note && isWord(note->crew) ? note->crew : newWord();
    Service::get()->call(this, "POST", str("/packs"), { { str("id"), wanted }, { str("share"), share }, { str("name"), shared->name() } }, [this, share, what, root, then](const Reply& reply) {
        const QString id = reply.body.value(str("id")).toString();
        if (!reply.ok || !isWord(id)) {
            emit told(share, what, !reply.message.isEmpty() ? reply.message : tr("Portal could not be reached. Try again in a moment."));
            return;
        }
        // Everybody who plays the pack hears of the list with its next version.
        auto now = Attachment::load(root);
        if (now && now->id == share && now->crew != id) {
            now->crew = id;
            if (!now->save(root)) {
                emit told(share, what, tr("Portal could not write to the pack's folder. Check that the drive has room, then try again."));
                return;
            }
        }
        refresh();
        then(id);
    });
}

// What a project and a version are called. A name that can't be had is worth no question to the player.
void PackCrew::learn(const QList<PackChange>& changes)
{
    Friends* friends = Friends::forWindow(m_window);
    if (!friends)
        return;
    QStringList versions;
    QStringList projects;
    for (const PackChange& change : changes) {
        if (change.what == PackChange::Do::Loader)
            continue;
        for (const QString& id : { change.version, change.wasVersion }) {
            if (!id.isEmpty() && !m_numbers.contains(id) && !versions.contains(id))
                versions.append(id);
        }
        if (!m_titles.contains(change.project) && !projects.contains(change.project))
            projects.append(change.project);
    }
    if (!versions.isEmpty()) {
        resolveVersions(friends->packApi(), this, versions, [this](const Classification& known) {
            for (auto it = known.facts.cbegin(); it != known.facts.cend(); ++it)
                m_numbers.insert(it.key(), it->number);
            for (auto it = known.titles.cbegin(); it != known.titles.cend(); ++it)
                m_titles.insert(it.key(), it.value());
            ++m_revision;
            emit changed();
        });
    } else {
        // Only things that went, by somebody who didn't know their version.
        for (qsizetype at = 0; at < projects.size(); at += 100) {
            friends->packApi()->projects(this, projects.mid(at, 100), [this](const ModrinthShared::Response& res) {
                if (!res.ok)
                    return;
                const auto titles = parseProjectTitles(res.json);
                for (auto it = titles.cbegin(); it != titles.cend(); ++it)
                    m_titles.insert(it.key(), it.value());
                ++m_revision;
                emit changed();
            });
        }
    }
}

// ---------------------------------------------------------------------------
// For the pages

QString PackCrew::nameOf(const PackChange& change) const
{
    if (change.what == PackChange::Do::Loader)
        return PortalAccount::loaderTitle(change.loader);
    const QString title = m_titles.value(change.project);
    if (!title.isEmpty())
        return title;
    return change.type == QLatin1String("mod") ? tr("A mod") : change.type == QLatin1String("shader") ? tr("A shader pack") : tr("A resource pack");
}

QVariantMap PackCrew::changeMap(const PackChange& change) const
{
    using Do = PackChange::Do;
    const bool loader = change.what == Do::Loader;
    const auto number = [&](const QString& version) { return loader ? version : m_numbers.value(version); };
    return { { str("kind"), change.what == Do::Add ? str("added") : change.what == Do::Remove ? str("removed") : str("updated") },
             { str("type"), loader ? str("loader") : change.type },
             { str("project"), change.project },
             { str("name"), nameOf(change) },
             { str("from"), number(change.wasVersion) },
             { str("to"), number(change.version) } };
}

QVariantMap PackCrew::setMap(const Set& set, PackNow* running) const
{
    QVariantList items;
    int waiting = 0;
    int live = 0;
    bool ending = false;
    for (const auto& [index, change] : set.items) {
        QVariantMap item = changeMap(change);
        item.insert(str("index"), index);
        item.insert(str("state"), change.is == PackChange::Is::Open ? str("waiting") : change.is == PackChange::Is::In ? str("in") : change.is == PackChange::Is::No ? str("no") : change.is == PackChange::Is::Live ? str("live") : str("back"));
        live += change.is == PackChange::Is::Live ? 1 : 0;
        ending = ending || (change.is == PackChange::Is::Live && change.until > 0);
        item.insert(str("version"), change.inVersion);
        // Everybody had it before the owner said anything.
        item.insert(str("counted"), change.madeFor > 0);
        waiting += change.is == PackChange::Is::Open ? 1 : 0;
        if (change.is == PackChange::Is::Open || (change.is == PackChange::Is::Live && running)) {
            const Stands stands = running ? howItStands(change, *running) : Stands::Fits;
            item.insert(str("stands"), stands == Stands::Fits ? str("fits") : stands == Stands::Done ? str("done") : str("differs"));
            // What the next one would find once this is in.
            if (running && stands == Stands::Fits)
                apply(change, running);
        }
        items.append(item);
    }
    return { { str("n"), set.n },
             { str("at"), set.at },
             { str("why"), set.why },
             { str("back"), set.back },
             { str("who"), set.who },
             { str("by"), set.by },
             { str("uuid"), set.who.isEmpty() ? QString() : dashedUuid(set.who) },
             { str("me"), !set.who.isEmpty() && set.who == Service::get()->id() },
             { str("version"), set.version },
             { str("waiting"), waiting },
             { str("direct"), set.direct },
             { str("live"), live },
             { str("ending"), ending },
             { str("items"), items } };
}

QVariantMap PackCrew::of(const QString& share) const
{
    SharedPack* shared = pack(share);
    const bool owns = shared && shared->role() == QLatin1String("owner");
    const Pack* one = packOf(share);
    if (!one) {
        return { { str("known"), false }, { str("mine"), owns }, { str("inside"), owns }, { str("name"), shared ? shared->name() : QString() }, { str("owner"), QVariantMap() },
                 { str("people"), QVariantList() }, { str("tests"), QVariantList() }, { str("waiting"), QVariantList() }, { str("clashes"), QVariantList() }, { str("already"), QVariantList() }, { str("history"), QVariantList() }, { str("open"), 0 }, { str("live"), 0 }, { str("change"), false }, { str("unsent"), false } };
    }
    std::optional<PackNow> running;
    if (const auto now = m_now.constFind(share); one->mine && now != m_now.cend())
        running = *now;
    QVariantList waiting;
    QVariantList already;
    QVariantList history;
    int open = 0;
    int live = 0;
    QList<Wish> wishes;
    for (const Set& set : one->sets) {
        if (!set.test.isEmpty())
            continue;
        for (const auto& [index, change] : set.items) {
            if (change.is == PackChange::Is::Open)
                wishes.append({ set.n, index, set.by, change });
            else if (change.is == PackChange::Is::Live)
                ++live;
        }
        const QVariantMap map = setMap(set, running ? &*running : nullptr);
        if (map.value(str("waiting")).toInt() > 0) {
            open += map.value(str("waiting")).toInt();
            waiting.append(map);
        } else if (map.value(str("live")).toInt() > 0) {
            already.prepend(map);
        } else {
            history.prepend(map);
        }
    }
    // A version nobody noted anything about is still one to go back to.
    if (one->inside && shared) {
        QSet<int> there;
        for (const QVariant& row : std::as_const(history))
            there.insert(row.toMap().value(str("version")).toInt());
        for (int version = std::max(1, shared->version() - kHistory + 1); version <= shared->version(); ++version) {
            if (there.contains(version) || m_broken.contains(share + QLatin1Char(' ') + QString::number(version)))
                continue;
            const auto before = std::find_if(history.begin(), history.end(), [&](const QVariant& row) {
                const int other = row.toMap().value(str("version")).toInt();
                return other > 0 && other < version;
            });
            history.insert(before, QVariantMap{ { str("n"), -version }, { str("version"), version }, { str("at"), 0 }, { str("why"), QString() }, { str("by"), QString() }, { str("me"), false },
                                                { str("unnoted"), true }, { str("items"), QVariantList() } });
        }
    }
    // Two who want different things of the same mod: side by side, so that choosing one is seen to leave the other.
    QVariantList clashing;
    for (const QList<Wish>& group : clashes(wishes)) {
        QVariantList choices;
        for (const Wish& wish : group)
            choices.append(QVariantMap{ { str("n"), wish.set }, { str("index"), wish.index }, { str("by"), wish.who }, { str("change"), changeMap(wish.change) } });
        clashing.append(QVariantMap{ { str("name"), nameOf(group.constFirst().change) }, { str("choices"), choices } });
    }
    QVariantList tests;
    for (const Test& test : one->tests) {
        QList<PackChange> changes;
        QStringList others;
        for (const Set& set : one->sets) {
            if (set.test != test.id)
                continue;
            if (set.who != test.who || set.who.isEmpty()) {
                const QString by = set.by.isEmpty() ? tr("someone you don't know") : set.who == Service::get()->id() ? tr("you") : set.by;
                if (!others.contains(by))
                    others.append(by);
            }
            for (const auto& item : set.items)
                changes.append(item.second);
        }
        QVariantList items;
        for (const PackChange& change : folded(changes))
            items.append(changeMap(change));
        QString here;
        for (const InstanceItem* item : m_library->instances()) {
            if (testOf(item->instanceId()).value(str("test")).toString() == test.id)
                here = item->instanceId();
        }
        const bool own = !test.who.isEmpty() && test.who == Service::get()->id();
        tests.append(QVariantMap{ { str("id"), test.id }, { str("name"), test.name }, { str("at"), test.at }, { str("base"), test.base }, { str("by"), test.by }, { str("me"), own },
                                  { str("mayEnd"), own || one->mine }, { str("only"), static_cast<int>(test.only.size()) }, { str("items"), items }, { str("others"), others }, { str("instanceId"), here } });
    }
    const auto note = shared && one->mine ? Attachment::load(rootOf(shared->instanceId())) : std::nullopt;
    return { { str("known"), one->read },
             { str("id"), one->id },
             { str("mine"), one->mine },
             { str("inside"), one->inside },
             { str("name"), shared ? shared->name() : one->name },
             { str("owner"), QVariantMap{ { str("id"), one->ownerId }, { str("name"), one->ownerName }, { str("uuid"), one->ownerId.isEmpty() ? QString() : dashedUuid(one->ownerId) } } },
             { str("people"), one->people },
             { str("tests"), tests },
             { str("change"), one->change },
             { str("waiting"), waiting },
             { str("clashes"), clashing },
             { str("already"), already },
             { str("history"), history.mid(0, kHistory) },
             { str("open"), open },
             { str("live"), live },
             // The pack's players know of its list, and so of the tests, only from the next version on.
             { str("unsent"), note && note->crew != note->crewSent } };
}

void PackCrew::look(const QString& share)
{
    const Pack* one = packOf(share);
    SharedPack* shared = pack(share);
    if (one) {
        lookAt(one->id);
    } else if (shared) {
        // Somebody who plays the pack: its own file says where the tests are.
        if (const auto note = Attachment::load(rootOf(shared->instanceId())); note && !note->crew.isEmpty())
            lookAt(note->crew);
    }
    if (!shared || shared->role() != QLatin1String("owner"))
        return;
    scan(shared->instanceId(), [this, share](bool ok, const PackNow& now) {
        if (!ok)
            return;
        m_now.insert(share, now);
        ++m_revision;
        emit changed();
    });
}

QVariantList PackCrew::friendsFor(const QString& share) const
{
    if (!Service::available())
        return {};
    const Pack* one = packOf(share);
    QStringList in;
    QVariantList first;
    if (one) {
        for (const QVariant& value : one->people) {
            QVariantMap person = value.toMap();
            in.append(person.value(str("id")).toString());
            person.insert(str("may"), true);
            first.append(person);
        }
    }
    QVariantList others;
    for (const PortalAccount::Person& person : Service::get()->people().friends()) {
        if (!in.contains(person.id))
            others.append(QVariantMap{ { str("id"), person.id }, { str("name"), person.name }, { str("uuid"), dashedUuid(person.id) }, { str("may"), false }, { str("change"), false } });
    }
    std::sort(others.begin(), others.end(), [](const QVariant& a, const QVariant& b) { return QString::localeAwareCompare(a.toMap().value(str("name")).toString(), b.toMap().value(str("name")).toString()) < 0; });
    return first + others;
}

void PackCrew::let(const QString& share, const QString& who, bool change)
{
    if (!isWord(who))
        return;
    withList(share, str("let"), [this, share, who, change](const QString& list) { call("PUT", QStringLiteral("/packs/%1/people/%2").arg(list, who), { { str("change"), change } }, share, str("let")); });
}

void PackCrew::unlet(const QString& share, const QString& who)
{
    if (const Pack* one = packOf(share); one && isWord(who))
        call("DELETE", QStringLiteral("/packs/%1/people/%2").arg(one->id, who), {}, share, str("unlet"));
}

void PackCrew::end(const QString& share)
{
    if (const Pack* one = packOf(share))
        call("DELETE", str("/packs/") + one->id, {}, share, str("end"), [this, id = one->id] { forget(id); });
}

// ---------------------------------------------------------------------------
// News

void PackCrew::announce(const Pack& one)
{
    if (!mine())
        return;
    // A list somebody started about a pack that names another one, or none: nothing is said of it.
    if (const Pack* counts = packOf(one.share); !counts || counts->id != one.id)
        return;
    const QString me = Service::get()->id();
    const QString key = str("crew.") + one.id + QLatin1Char('.');
    const auto changes = [](int many) { return tr("%Ln changes", "", many); };

    // To the owner: what waits for an answer, however many sent something.
    QStringList from;
    int open = 0;
    int newest = 0;
    for (const Set& set : one.sets) {
        const auto waiting = static_cast<int>(std::count_if(set.items.cbegin(), set.items.cend(), [](const auto& item) { return item.second.is == PackChange::Is::Open; }));
        if (!set.test.isEmpty() || waiting == 0 || set.who == me)
            continue;
        open += waiting;
        newest = std::max(newest, set.n);
        if (!set.by.isEmpty() && !from.contains(set.by))
            from.append(set.by);
    }
    if (one.mine && open > 0) {
        Notices::Notice notice;
        notice.key = key + str("waiting");
        notice.stamp = QString::number(newest);
        notice.counts = true;
        notice.act = Notices::Act::Answer;
        notice.weight = Notices::Weight::Soon;
        notice.title = from.size() == 1 ? tr("%1 suggests %2 for %3").arg(from.constFirst(), changes(open), one.name) : tr("Waiting for you: %1 for %2").arg(changes(open), one.name);
        notice.detail = tr("Your friends get them once you approve.");
        notice.person = from.size() == 1 ? from.constFirst() : QString();
        notice.button = tr("Take a look");
        notice.action = str("crew.show:") + one.share;
        NoticeCentre::tell(notice);
    } else {
        NoticeCentre::settle(key + str("waiting"));
    }
    // To the owner, too: what went to everybody without them.
    QStringList by;
    int live = 0;
    int last = 0;
    for (const Set& set : one.sets) {
        const auto many = static_cast<int>(std::count_if(set.items.cbegin(), set.items.cend(), [](const auto& item) { return item.second.is == PackChange::Is::Live; }));
        if (many == 0)
            continue;
        live += many;
        last = std::max(last, set.n);
        if (!set.by.isEmpty() && !by.contains(set.by))
            by.append(set.by);
    }
    if (one.mine && live > 0) {
        Notices::Notice notice;
        notice.key = key + str("live");
        notice.stamp = QString::number(last);
        notice.counts = true;
        notice.act = Notices::Act::See;
        notice.weight = Notices::Weight::Soon;
        notice.title = by.size() == 1 ? tr("%1 made %2 to %3").arg(by.constFirst(), changes(live), one.name) : tr("Your friends made %1 to %2").arg(changes(live), one.name);
        notice.detail = tr("Your friends get them. Your own copy isn't updated yet.");
        notice.person = by.size() == 1 ? by.constFirst() : QString();
        notice.button = tr("Take a look");
        notice.action = str("crew.show:") + one.share;
        NoticeCentre::tell(notice);
    } else {
        NoticeCentre::settle(key + str("live"));
    }
    if (one.mine)
        return;

    if (one.inside) {
        Notices::Notice notice;
        notice.key = key + str("in");
        notice.stamp = one.change ? one.id + str(".change") : one.id;
        notice.act = Notices::Act::See;
        notice.weight = Notices::Weight::Soon;
        notice.title = one.change ? tr("%2 lets you change %1").arg(one.name, one.ownerName) : tr("%2 lets you suggest changes to %1").arg(one.name, one.ownerName);
        notice.detail = one.change ? tr("Your changes go straight to everyone, with your name on them.") : tr("Change it in your own instance, then suggest what you changed.");
        notice.person = one.ownerName;
        notice.button = tr("Take a look");
        notice.action = str("crew.show:") + one.share;
        NoticeCentre::tell(notice);
    }

    // To whoever suggested something: what became of the newest that was answered.
    const Set* answered = nullptr;
    for (const Set& set : one.sets) {
        const bool done = std::none_of(set.items.cbegin(), set.items.cend(), [](const auto& item) { return item.second.is == PackChange::Is::Open; });
        const bool byOwner = std::any_of(set.items.cbegin(), set.items.cend(), [](const auto& item) { return item.second.is == PackChange::Is::In || item.second.is == PackChange::Is::No; });
        if (set.test.isEmpty() && !set.who.isEmpty() && set.who == me && done && byOwner)
            answered = &set;
    }
    if (answered) {
        const auto in = static_cast<int>(std::count_if(answered->items.cbegin(), answered->items.cend(), [](const auto& item) { return item.second.is == PackChange::Is::In; }));
        Notices::Notice notice;
        notice.key = key + str("answer");
        notice.stamp = QString::number(answered->n);
        notice.act = Notices::Act::See;
        notice.weight = Notices::Weight::Soon;
        notice.title = in == 0                         ? tr("%1 didn't accept your changes to %2").arg(one.ownerName, one.name)
                       : in == static_cast<int>(answered->items.size()) ? tr("Your changes are now in %1").arg(one.name)
                                                       : tr("%1 of your %2 made it into %3").arg(in).arg(changes(static_cast<int>(answered->items.size())), one.name);
        notice.detail = in > 0 ? tr("They're in version %1.").arg(answered->version) : answered->why;
        notice.person = one.ownerName;
        notice.button = tr("Take a look");
        notice.action = str("crew.show:") + one.share;
        NoticeCentre::tell(notice);
    }

    // To whoever tries a test version: there is more of it.
    for (const InstanceItem* item : m_library->instances()) {
        const QVariantMap test = testOf(item->instanceId());
        const QString about = str("crew.test.") + item->instanceId();
        if (test.value(str("list")).toString() != one.id)
            continue;
        const int news = test.value(str("news")).toInt();
        if (news == 0) {
            NoticeCentre::settle(about);
            continue;
        }
        Notices::Notice notice;
        notice.key = about;
        notice.stamp = QString::number(test.value(str("newest")).toInt());
        notice.act = Notices::Act::Update;
        notice.weight = Notices::Weight::Soon;
        notice.title = tr("%1 added to the test %2").arg(changes(news), test.value(str("name")).toString());
        notice.detail = tr("Only this instance changes. The pack stays as it is.");
        notice.button = tr("See what's new");
        notice.action = str("crew.bring:") + item->instanceId();
        NoticeCentre::tell(notice);
    }
}

// ---------------------------------------------------------------------------
// What is here

void PackCrew::scan(const QString& instanceId, const Scanned& then)
{
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
    Friends* friends = Friends::forWindow(m_window);
    // What it runs on is read from its file the first time somebody asks. Unread, it would look like a pack without a loader.
    auto* minecraft = dynamic_cast<MinecraftInstance*>(instance);
    if (!minecraft || !friends || !minecraft->loadedPackProfile())
        return then(false, {});
    const PortalAccount::Game game = PortalAccount::gameOf(instance);
    PackNow now;
    now.loader = game.loader;
    now.loaderVersion = game.loaderVersion;
    (void)QtConcurrent::run([root = instance->gameRoot()] { return scanGameRoot(root); }).then(this, [this, then, now, api = friends->packApi()](const ScanResult& scan) {
        classifyScan(api, this, scan, [this, then, now, scan](bool ok, const Classification& known) {
            if (!ok)
                return then(false, {});
            for (auto it = known.facts.cbegin(); it != known.facts.cend(); ++it)
                m_numbers.insert(it.key(), it->number);
            for (auto it = known.titles.cbegin(); it != known.titles.cend(); ++it)
                m_titles.insert(it.key(), it.value());
            PackNow out = now;
            out.files = snapshotOf(buildManifestRows(scan, known));
            then(true, out);
        });
    });
}

void PackCrew::apart(const QString& instanceId, const std::function<void(const Apart&)>& then)
{
    const auto shared = Attachment::load(rootOf(instanceId));
    const auto failed = [then](const QString& why) {
        Apart out;
        out.problem = why;
        then(out);
    };
    if (!shared)
        return failed(tr("This is not a shared pack."));
    scan(instanceId, [this, shared, failed, then](bool ok, const PackNow& now) {
        if (!ok)
            return failed(tr("Modrinth could not be reached, so Portal can't tell what is different here."));
        // The pack as this version of it was, not as it is here.
        Apart out;
        out.now = now;
        // Its owner has no list of what came with it. What went out is asked for.
        if (!shared->isMember()) {
            if (shared->appliedVersion < 1)
                return failed(tr("No version of this pack has been shared yet."));
            versionOf(shared->id, shared->appliedVersion, now, [then, failed, out](const Version& sent) mutable {
                if (!sent.problem.isEmpty())
                    return failed(sent.problem);
                out.before = sent.what;
                out.what = packDifference(out.before, out.now);
                then(out);
            });
            return;
        }
        out.before.loader = shared->packLoader.section(QLatin1Char('/'), 0, 0);
        out.before.loaderVersion = shared->packLoader.section(QLatin1Char('/'), 1);
        // A pack from before Portal wrote that down: nothing is said about the loader.
        if (out.before.loader.isEmpty()) {
            out.before.loader = now.loader;
            out.before.loaderVersion = now.loaderVersion;
        }
        QStringList versions;
        for (const auto& file : shared->managedFiles) {
            // What the owner made optional and is switched off here is no change to the pack.
            if (!file.optionalKey.isEmpty() && shared->disabledOptional.contains(file.optionalKey))
                continue;
            SnapshotFile one;
            one.rel = file.rel;
            one.sha1 = file.sha1;
            one.source = file.source;
            out.before.files.append(one);
            if (const QString version = versionIdOfSource(file.source); !version.isEmpty() && !versions.contains(version))
                versions.append(version);
        }
        const SharedPack* here = pack(shared->id);
        out.behind = here && here->updateAvailable();
        resolveVersions(Friends::forWindow(m_window)->packApi(), this, versions, [this, then, failed, out](const Classification& known) mutable {
            for (auto it = known.titles.cbegin(); it != known.titles.cend(); ++it)
                m_titles.insert(it.key(), it.value());
            for (SnapshotFile& file : out.before.files) {
                const QString version = versionIdOfSource(file.source);
                if (version.isEmpty())
                    continue;
                const auto facts = known.facts.constFind(version);
                // Without knowing what one of them is, it would look like it had been taken out.
                if (facts == known.facts.cend())
                    return failed(tr("Portal could not get the details of every mod in the pack from Modrinth. Try again in a moment."));
                file.projectId = facts->projectId;
                m_numbers.insert(version, facts->number);
                if (file.sha1.isEmpty())
                    file.sha1 = facts->sha1;
            }
            out.what = packDifference(out.before, out.now);
            then(out);
        });
    });
}

void PackCrew::compare(const QString& instanceId)
{
    const QString root = rootOf(instanceId);
    const auto failed = [this, instanceId](const QString& why) { emit compared(instanceId, { { str("changes"), QVariantList() }, { str("unlisted"), QStringList() }, { str("failed"), why } }); };
    const auto say = [this, instanceId](const QString& share, const QString& test, const PackNow& before, const PackNow& now, const PackDifference& apart, bool behind) {
        Compared out;
        out.before = before;
        out.behind = behind;
        out.share = share;
        out.test = test;
        out.now = now;
        // What waits for an answer already is not sent a second time.
        QList<PackChange> sent;
        if (const Pack* one = packOf(share)) {
            for (const Set& set : one->sets) {
                if (set.who != Service::get()->id() || set.test != test)
                    continue;
                for (const auto& item : set.items) {
                    const bool open = item.second.is == PackChange::Is::Open || item.second.is == PackChange::Is::Live;
                    if (!open || !test.isEmpty())
                        continue;
                    PackChange plain = item.second;
                    plain.is = PackChange::Is::Open;
                    plain.madeFor = 0;
                    sent.append(plain);
                }
            }
        }
        QVariantList rows;
        for (const PackChange& change : apart.changes) {
            if (sent.contains(change))
                continue;
            out.changes.append(change);
            rows.append(changeMap(change));
        }
        m_compared.insert(instanceId, out);
        emit compared(instanceId, { { str("changes"), rows }, { str("unlisted"), apart.unlisted }, { str("sent"), static_cast<int>(sent.size()) }, { str("behind"), behind }, { str("failed"), QString() } });
    };
    if (const auto note = readNote(root)) {
        scan(instanceId, [note, say, failed](bool ok, const PackNow& now) {
            if (!ok)
                return failed(tr("Modrinth could not be reached, so Portal can't tell what is different here."));
            say(note->share, note->test, note->then, now, packDifference(note->then, now), false);
        });
        return;
    }
    const auto shared = Attachment::load(root);
    apart(instanceId, [say, failed, share = shared ? shared->id : QString()](const Apart& found) {
        if (!found.problem.isEmpty())
            return failed(found.problem);
        say(share, {}, found.before, found.now, found.what, found.behind);
    });
}

void PackCrew::putRight(const QString& instanceId, const std::function<bool(const QJsonObject&)>& keep)
{
    m_touched = false;
    const auto shared = Attachment::load(rootOf(instanceId));
    const QString share = shared ? shared->id : QString();
    apart(instanceId, [this, instanceId, share, keep](const Apart& found) {
        const auto failed = [&](const QString& why) { emit told(share, str("right"), why); };
        if (!found.problem.isEmpty())
            return failed(found.problem);
        const BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
        if (!instance || instance->isRunning())
            return failed(tr("Close the game first."));
        const QString game = instance->gameRoot() + QLatin1Char('/');
        QList<PackChange> back;
        QStringList on;
        for (PackChange change : found.what.changes) {
            if (change.what == PackChange::Do::Add)
                continue;
            if (change.what == PackChange::Do::Remove) {
                const SnapshotFile* was = fileOf(change.project, found.before);
                if (was && QFile::exists(game + was->rel + str(".disabled")) && !QFile::exists(game + was->rel)) {
                    on.append(was->rel);
                    continue;
                }
                change.what = PackChange::Do::Add;
            }
            std::swap(change.version, change.wasVersion);
            std::swap(change.sha1, change.wasSha1);
            back.append(change);
        }
        if (!back.isEmpty() || !on.isEmpty()) {
            QJsonArray changes;
            for (const PackChange& change : wayBack(back))
                changes.append(change.json());
            if (!keep({ { str("changes"), changes }, { str("off"), QJsonArray::fromStringList(on) } }))
                return failed(tr("Nothing was changed, because Portal could not save how to undo it."));
        }
        const int turn = m_turn;
        begin(share, instanceId, back, std::nullopt, true);
        // Unless something else is under way, and then it has said so.
        if (turn != m_turn && busy())
            m_work.on = on;
    });
}

void PackCrew::undoRight(const QString& instanceId, const QJsonObject& was)
{
    m_touched = false;
    const auto shared = Attachment::load(rootOf(instanceId));
    const QString share = shared ? shared->id : QString();
    scan(instanceId, [this, instanceId, share, was](bool ok, const PackNow& now) {
        if (!ok) {
            emit told(share, str("right"), tr("Modrinth could not be reached, so nothing was changed."));
            return;
        }
        // Only what is still as it was put: anything changed since is somebody's own doing.
        QList<PackChange> back;
        for (const QJsonValue& value : was.value(str("changes")).toArray()) {
            const auto change = PackChange::read(value.toObject());
            if (!change)
                continue;
            const SnapshotFile* there = change->what == PackChange::Do::Loader ? nullptr : fileOf(change->project, now);
            if (change->what == PackChange::Do::Loader ? now.loader == change->loader && now.loaderVersion == change->wasVersion : there && there->sha1 == change->wasSha1)
                back.append(*change);
        }
        QStringList off;
        for (const QJsonValue& value : was.value(str("off")).toArray()) {
            if (std::any_of(now.files.cbegin(), now.files.cend(), [&](const SnapshotFile& file) { return file.rel == value.toString(); }))
                off.append(value.toString());
        }
        if (back.isEmpty() && off.isEmpty()) {
            emit told(share, str("right"), tr("It was changed again since then, so it can't be undone."));
            return;
        }
        const int turn = m_turn;
        begin(share, instanceId, back, std::nullopt, true);
        if (turn != m_turn && busy())
            m_work.off = off;
    });
}

void PackCrew::nameThem(const QStringList& projects)
{
    QList<PackChange> asked;
    for (const QString& project : projects) {
        PackChange one;
        one.what = PackChange::Do::Remove;
        one.project = project;
        asked.append(one);
    }
    learn(asked);
}

// Pressed before compared() came, or once more before it came again. Whoever pressed waits for an answer.
void PackCrew::notYet(const QString& instanceId, const QString& what)
{
    const QString root = rootOf(instanceId);
    const auto note = readNote(root);
    const auto shared = Attachment::load(root);
    const QString share = note ? note->share : shared ? shared->id : QString();
    emit told(share, what, tr("Portal is still looking at your files. Try again in a moment."));
}

void PackCrew::suggest(const QString& instanceId, const QList<int>& which, const QString& why)
{
    const auto it = m_compared.constFind(instanceId);
    if (it == m_compared.cend())
        return notYet(instanceId, str("suggest"));
    const Compared apart = *it;
    const Pack* one = packOf(apart.share);
    QList<PackChange> chosen;
    QJsonArray items;
    for (const int index : which) {
        if (index >= 0 && index < apart.changes.size()) {
            chosen.append(apart.changes.at(index));
            items.append(apart.changes.at(index).json());
        }
    }
    if (!one || items.isEmpty()) {
        emit told(apart.share, str("suggest"), one ? tr("Choose what to send first.") : tr("You no longer manage this pack."));
        return;
    }
    if (items.size() > kAtOnce) {
        emit told(apart.share, str("suggest"), tr("More than 100 changes at once are too many. Send them in parts."));
        return;
    }
    QJsonObject body{ { str("items"), items }, { str("why"), why.simplified().left(200) } };
    if (!apart.test.isEmpty())
        body.insert(str("test"), apart.test);
    body.insert(str("key"), keyFor(one->id, body));
    call("POST", QStringLiteral("/packs/%1/changes").arg(one->id), body, apart.share, str("suggest"), [this, instanceId, chosen, apart] {
        m_compared.remove(instanceId);
        if (apart.test.isEmpty())
            return;
        // They are part of the test now, and here already.
        const QString root = rootOf(instanceId);
        if (auto note = readNote(root); note && note->test == apart.test) {
            for (const PackChange& change : chosen)
                apply(change, &note->then);
            (void)writeNote(root, *note);
            m_tests.remove(instanceId);
        }
    });
}

bool PackCrew::busy() const
{
    return !m_work.phase.isEmpty() && m_work.phase != QLatin1String("failed") && m_work.phase != QLatin1String("done") && m_work.phase != QLatin1String("trouble");
}

void PackCrew::change(const QString& instanceId, const QList<int>& which, const QString& why)
{
    const auto it = m_compared.constFind(instanceId);
    if (it == m_compared.cend() || !it->test.isEmpty())
        return notYet(instanceId, str("change"));
    Sending next;
    next.share = it->share;
    next.instanceId = instanceId;
    next.why = why.simplified().left(200);
    next.before = it->before;
    next.from = instanceId;
    next.known = laidIn(rootOf(instanceId));
    for (const int index : which) {
        if (index >= 0 && index < it->changes.size())
            next.changes.append(it->changes.at(index));
    }
    if (it->behind) {
        // Made on top of an older version it would undo what others did since.
        emit told(it->share, str("change"), tr("Get the newest version of the pack first, then send this."));
        return;
    }
    sendLive(next);
}

// Everybody gets these without anybody asking them, so what others did since this player last looked comes first.
void PackCrew::sendLive(Sending sending)
{
    const QString share = sending.share;
    const Pack* one = packOf(share);
    const SharedPack* shared = pack(share);
    m_sending.reset();
    if (!one || !shared || !one->change) {
        emit told(share, str("change"), tr("Only the pack's owner can approve changes. You can suggest this one."));
        return;
    }
    if (sending.changes.size() > kAtOnce) {
        emit told(share, str("change"), tr("More than 100 changes at once are too many. Send them in parts."));
        return;
    }
    // What counts already and isn't in these files, whoever was first. A newer version has to come here before anything
    // is said about it.
    const QString me = Service::get()->id();
    struct Theirs {
        PackChange change;
        QString by;
        QStringList places;
    };
    QHash<QString, Theirs> theirs;
    for (const Set& set : one->sets) {
        if (!set.test.isEmpty())
            continue;
        if (set.version > shared->version()) {
            emit told(share, str("change"), tr("Get the newest version of the pack first, then send this."));
            return;
        }
        if (!set.who.isEmpty() && set.who == me)
            continue;
        for (const auto& [index, change] : set.items) {
            if (change.is != PackChange::Is::Live || sending.known.contains(placeOf(set.n, index)))
                continue;
            Theirs& there = theirs[change.subject()];
            there.change = change;
            there.by = set.by;
            there.places.append(placeOf(set.n, index));
        }
    }
    QVariantList about;
    for (int i = 0; i < sending.changes.size(); ++i) {
        const PackChange& mine = sending.changes.at(i);
        const auto other = theirs.constFind(mine.subject());
        if (other == theirs.cend())
            continue;
        if (!clash(mine, other->change))
            continue;
        sending.against.append({ i, other->change, other->places });
        about.append(QVariantMap{ { str("index"), i }, { str("by"), other->by.isEmpty() ? tr("Someone") : other->by }, { str("mine"), changeMap(mine) }, { str("theirs"), changeMap(other->change) } });
    }
    if (!about.isEmpty()) {
        m_sending = sending;
        emit clashed(share, about);
        return;
    }
    QJsonArray items;
    for (const PackChange& mine : std::as_const(sending.changes)) {
        // Somebody did the very same meanwhile.
        const auto other = theirs.constFind(mine.subject());
        if (other != theirs.cend() && !onTopOf(mine, other->change))
            continue;
        items.append(mine.json());
    }
    if (items.isEmpty()) {
        m_compared.remove(sending.instanceId);
        emit told(share, str("change"), {});
        return;
    }
    if (!sending.checked && !sending.from.isEmpty())
        return tryOut(sending);
    QJsonObject body{ { str("rev"), one->rev }, { str("base"), std::max(0, shared->version()) }, { str("items"), items }, { str("why"), sending.why } };
    if (!sending.ends.isEmpty())
        body.insert(str("ends"), sending.ends);
    const QString key = keyFor(one->id, { { str("items"), items } });
    body.insert(str("key"), key);
    Service::get()->call(this, "POST", QStringLiteral("/packs/%1/live").arg(one->id), body, [this, sending, share, key, list = one->id](const Reply& reply) mutable {
        answeredFor(key, reply);
        if (reply.ok) {
            m_compared.remove(sending.instanceId);
            lookAt(list);
            emit told(share, str("change"), {});
            return;
        }
        if (reply.error != QLatin1String("moved") || ++sending.tries > 3) {
            // The right may be gone since the window opened.
            lookAt(list);
            emit told(share, str("change"), reply.error == QLatin1String("moved") ? tr("Get the newest version of the pack first, then send this.") : !reply.message.isEmpty() ? reply.message : tr("Portal did not answer, so this may not have been sent. Send it again. It won't be sent twice."));
            return;
        }
        Service::get()->call(this, "GET", str("/packs/") + list, {}, [this, sending, share, list](const Reply& now) {
            if (!now.ok) {
                emit told(share, str("change"), !now.message.isEmpty() ? now.message : tr("Portal could not be reached. Nothing was sent."));
                return;
            }
            read(list, now.body);
            sendLive(sending);
        });
    });
}

// The files of what goes out, side by side: what the pack has, with these changes and without anything else that is in the
// instance. Friends would find out otherwise.
void PackCrew::tryOut(const Sending& sending)
{
    const InstanceItem* item = m_library->itemFor(sending.from);
    MinecraftInstance* instance = item ? item->instance() : nullptr;
    Sending next = sending;
    next.checked = true;
    if (!instance)
        return sendLive(next);
    if (busy()) {
        emit told(sending.share, str("change"), tr("Portal is still putting changes into another pack. Try again when it is done."));
        return;
    }
    ++m_turn;
    m_work = {};
    m_work.share = sending.share;
    m_work.instanceId = sending.instanceId;
    phase(str("checking"), tr("Checking that it still starts"), 1);
    PackNow wanted = sending.before;
    for (const PackChange& change : sending.changes)
        apply(change, &wanted);
    const auto done = [this, turn = m_turn, next](const std::optional<QStringList>& troubles) {
        if (turn != m_turn)
            return;
        if (troubles && troubles->isEmpty()) {
            m_work = {};
            emit workChanged();
            return sendLive(next);
        }
        m_held = next;
        // Nothing goes out unchecked without its sender knowing.
        m_work.unchecked = !troubles;
        m_work.troubles = troubles ? *troubles : QStringList{ tr("Not all of the pack's files are here, or Modrinth did not answer just now.") };
        phase(str("trouble"));
        emit told(next.share, str("held"), {});
    };
    scan(sending.from, [this, done, wanted, had = sending.before, id = sending.from, mods = instance->modsRoot(), game = instance->gameRoot(), facts = gameFactsOf(item)](bool ok, const PackNow& here) {
        if (!ok)
            return done(std::nullopt);
        QStringList files;
        bool whole = true;
        for (const SnapshotFile& file : wanted.files) {
            if (typeOfFolder(file.rel) != QLatin1String("mod"))
                continue;
            const auto same = std::find_if(here.files.cbegin(), here.files.cend(), [&](const SnapshotFile& other) { return other.sha1 == file.sha1 || (!file.projectId.isEmpty() && other.projectId == file.projectId); });
            const SnapshotFile* was = same == here.files.cend() ? fileOf(file.projectId, had) : nullptr;
            const QString path = same != here.files.cend() ? game + QLatin1Char('/') + same->rel : was ? game + QLatin1Char('/') + was->rel + str(".disabled") : QString();
            whole = whole && !path.isEmpty() && QFile::exists(path);
            files.append(path);
        }
        // Without all of its files nothing can be said about it.
        if (!whole)
            return done(std::nullopt);
        (void)QtConcurrent::run([files, id, mods, game, facts]() -> std::optional<QStringList> {
            const QTemporaryDir beside(game + str("/.portal-check-XXXXXX"));
            for (const QString& file : files) {
                QString name = fileName(file);
                if (name.endsWith(str(".disabled")))
                    name.chop(9);
                const QString to = beside.filePath(name);
                std::error_code failed;
                std::filesystem::create_hard_link(StringUtils::toStdString(file), StringUtils::toStdString(to), failed);
                if (failed && !QFile::copy(file, to))
                    return std::nullopt;
            }
            if (!beside.isValid())
                return std::nullopt;
            QStringList out;
            for (const ModTrouble& one : modTroubles({}, beside.path(), game, facts, {}).list)
                out.append(one.title);
            return out;
        }).then(this, done);
    });
}

void PackCrew::settle(const QList<int>& mine)
{
    if (!m_sending)
        return;
    Sending next = *std::exchange(m_sending, std::nullopt);
    QList<PackChange> keep;
    for (int i = 0; i < next.changes.size(); ++i) {
        const auto other = std::find_if(next.against.cbegin(), next.against.cend(), [i](const auto& one) { return one.index == i; });
        if (other == next.against.cend()) {
            keep.append(next.changes.at(i));
            continue;
        }
        next.known += other->places;
        apply(other->theirs, &next.before);
        if (mine.contains(i)) {
            if (const auto on = onTopOf(next.changes.at(i), other->theirs))
                keep.append(*on);
        }
    }
    next.changes = keep;
    next.against.clear();
    next.tries = 0;
    // It is another set now, over other mods.
    next.checked = false;
    if (keep.isEmpty()) {
        emit told(next.share, str("change"), {});
        return;
    }
    sendLive(next);
}

void PackCrew::versionOf(const QString& share, int number, const PackNow& now, const std::function<void(const Version&)>& then)
{
    const auto failed = [then](const QString& why) {
        Version out;
        out.problem = why;
        then(out);
    };
    Friends* friends = Friends::forWindow(m_window);
    if (!friends)
        return failed(tr("Modrinth could not be reached. Try again in a moment."));
    SocialApi* api = friends->packApi();
    api->packVersion(this, share, number, [this, api, share, number, now, then, failed](const ModrinthShared::Response& res) {
        if (!res.ok)
            return failed(res.status == 404 ? tr("Modrinth does not have version %1 any more.").arg(number) : tr("Modrinth could not be reached. Try again in a moment."));
        const auto remote = parseRemoteVersion(res.json);
        if (remote && !remote->ready && remote->version == number) {
            // A push that broke off. Nobody ever had it, so it is not in the list either from now on.
            if (const QString key = share + QLatin1Char(' ') + QString::number(number); !m_broken.contains(key)) {
                m_broken.insert(key);
                ++m_revision;
                emit changed();
            }
            Version out;
            out.problem = tr("Version %1 was never fully uploaded, so no one got it. Pick another one.").arg(number);
            out.broken = true;
            return then(out);
        }
        if (!remote || remote->version != number)
            return failed(tr("Portal could not read Modrinth's answer about version %1.").arg(number));
        resolveVersions(api, this, remote->modrinthIds, [this, remote, now, then, failed](const Classification& known) {
            for (auto it = known.facts.cbegin(); it != known.facts.cend(); ++it)
                m_numbers.insert(it.key(), it->number);
            for (auto it = known.titles.cbegin(); it != known.titles.cend(); ++it)
                m_titles.insert(it.key(), it.value());
            Version out;
            out.minecraft = remote->gameVersion;
            out.what = PortalSocial::packOf(*remote, known.facts);
            for (SnapshotFile& file : out.what.files) {
                if (!file.projectId.isEmpty())
                    continue;
                // The very same one is here, and that says what it is.
                const auto same = std::find_if(now.files.cbegin(), now.files.cend(), [&](const SnapshotFile& other) { return other.source == file.source && !other.projectId.isEmpty(); });
                // Without knowing what one of them is, it would look like it had never been there.
                if (same == now.files.cend())
                    return failed(tr("Some mods in version %1 are no longer on Modrinth, or Modrinth didn't list them all.").arg(remote->version));
                file = *same;
            }
            for (const ExternalFile& file : remote->externalFiles) {
                const QString folder = file.type == QLatin1String("mod") ? str("mods/") : file.type == QLatin1String("resourcepack") ? str("resourcepacks/") : file.type == QLatin1String("shader") ? str("shaderpacks/") : QString();
                if (folder.isEmpty())
                    continue;
                const auto same = std::find_if(now.files.cbegin(), now.files.cend(), [&](const SnapshotFile& other) { return other.rel == folder + file.name; });
                if (same != now.files.cend())
                    out.what.files.append(*same);
                else
                    out.loose.append(file.name);
            }
            then(out);
        });
    });
}

void PackCrew::asShared(const QString& share, const std::function<void(const QString&, const PackNow&)>& then)
{
    const SharedPack* shared = pack(share);
    if (!shared)
        return then(tr("This pack is not shared any more."), {});
    if (shared->role() != QLatin1String("owner")) {
        apart(shared->instanceId(), [then](const Apart& found) { then(!found.problem.isEmpty() ? found.problem : found.behind ? tr("Get the newest version of the pack first.") : QString(), found.before); });
        return;
    }
    // The owner's own files can be ahead of what went out.
    scan(shared->instanceId(), [this, share, version = shared->version(), then](bool ok, const PackNow& now) {
        if (!ok || version < 1)
            return then(ok ? QString() : tr("Modrinth could not be reached, so Portal can't tell what is in the pack."), now);
        versionOf(share, version, now, [then](const Version& out) { then(out.problem, out.what); });
    });
}

void PackCrew::planBack(const QString& share, int version)
{
    const Pack* one = packOf(share);
    const SharedPack* shared = pack(share);
    if (!one || !one->inside || !shared || version < 1)
        return;
    m_back = {};
    m_back.share = share;
    m_back.version = version;
    ++m_revision;
    emit changed();
    const auto still = [this, share, version] { return m_back.share == share && m_back.version == version; };
    const auto failed = [this, still](const QString& why) {
        if (!still())
            return;
        m_back.problem = why;
        ++m_revision;
        emit changed();
    };
    auto* instance = dynamic_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(shared->instanceId()));
    if (!instance || !instance->loadedPackProfile())
        return failed(tr("Portal could not read this pack's Minecraft version and loader, so nothing was changed."));
    const QString minecraft = PortalAccount::gameOf(instance).minecraft;
    const auto from = [this, share, version, still, failed, minecraft](const PackNow& now) {
        versionOf(share, version, now, [this, version, still, failed, minecraft, now](const Version& then) {
            if (!still())
                return;
            if (!then.problem.isEmpty())
                return failed(then.problem);
            if (then.minecraft != minecraft)
                return failed(tr("Version %1 was for Minecraft %2. Portal can't take a pack back to another Minecraft version.").arg(version).arg(then.minecraft));
            if (then.what.loader != now.loader)
                return failed(tr("Version %1 ran on another mod loader. Portal can't take a pack back to that.").arg(version));
            m_back.changes = packDifference(now, then.what).changes;
            m_back.loose = then.loose;
            m_back.ready = true;
            ++m_revision;
            emit changed();
        });
    };
    // The owner's own files are what the next version is made of. For anybody else it is the pack as they have it.
    if (one->mine) {
        scan(shared->instanceId(), [from, failed](bool ok, const PackNow& now) { ok ? from(now) : failed(tr("Modrinth could not be reached. Try again in a moment.")); });
        return;
    }
    asShared(share, [from, failed](const QString& problem, const PackNow& now) { problem.isEmpty() ? from(now) : failed(problem); });
}

QVariantMap PackCrew::backTo(const QString& share, int version) const
{
    const Pack* one = packOf(share);
    const bool here = one && m_back.share == share && m_back.version == version;
    QVariantList changes;
    int live = 0;
    if (here) {
        for (const PackChange& change : m_back.changes)
            changes.append(changeMap(change));
        for (const Set& set : one->sets)
            live += one->mine ? static_cast<int>(std::count_if(set.items.cbegin(), set.items.cend(), [](const auto& item) { return item.second.is == PackChange::Is::Live; })) : 0;
    }
    return { { str("ready"), here && m_back.ready }, { str("problem"), here ? m_back.problem : QString() }, { str("changes"), changes }, { str("live"), live }, { str("loose"), here ? m_back.loose : QStringList() } };
}

void PackCrew::goBack(const QString& share, int version)
{
    const Pack* one = packOf(share);
    const SharedPack* shared = pack(share);
    if (!one || !shared || m_back.share != share || m_back.version != version || !m_back.ready)
        return;
    if (!one->mine) {
        if (!m_back.changes.isEmpty())
            wish(share, m_back.changes, tr("Back to version %1").arg(version), {});
        return;
    }
    // What friends made since and the owner has no version of yet would lie over the old one.
    int stopLive = 0;
    for (const Set& set : one->sets) {
        if (std::any_of(set.items.cbegin(), set.items.cend(), [](const auto& item) { return item.second.is == PackChange::Is::Live; }))
            stopLive = std::max(stopLive, set.n);
    }
    const bool free = !busy();
    begin(share, shared->instanceId(), m_back.changes, std::nullopt, false, stopLive);
    if (free)
        m_work.backTo = version;
}

void PackCrew::wish(const QString& share, const QList<PackChange>& changes, const QString& why, const QString& ends)
{
    const Pack* one = packOf(share);
    const SharedPack* shared = pack(share);
    if (!one || !shared)
        return;
    // The owner goes back in their own instance, and that goes out as a version. A test of theirs is a suggestion they
    // take in themselves, so that it is kept with its name.
    if (one->mine && ends.isEmpty())
        return begin(share, shared->instanceId(), changes, std::nullopt);
    if (one->change) {
        // Said of the pack as it is now: a test began at an older version of it.
        apart(shared->instanceId(), [this, share, changes, why, ends, instanceId = shared->instanceId()](const Apart& found) {
            const Pack* still = packOf(share);
            if (!still || !found.problem.isEmpty() || found.behind) {
                emit told(share, str("change"), found.behind ? tr("Get the newest version of the pack first, then send this.") : found.problem);
                return;
            }
            Sending next;
            next.share = share;
            next.instanceId = instanceId;
            next.why = why;
            next.ends = ends;
            next.before = found.before;
            next.known = laidIn(rootOf(instanceId));
            // Of a test the files are in its own instance. An earlier version started when it went out.
            for (const InstanceItem* item : m_library->instances()) {
                if (!ends.isEmpty() && noteOf(item->instanceId()).test == ends)
                    next.from = item->instanceId();
            }
            for (const PackChange& change : changes) {
                if (const auto said = saidOf(change, found.before))
                    next.changes.append(*said);
            }
            if (next.changes.isEmpty()) {
                emit told(share, str("change"), tr("The pack is like that already."));
                return;
            }
            sendLive(next);
        });
        return;
    }
    if (changes.size() > kAtOnce) {
        emit told(share, str("suggest"), tr("More than 100 things are different. That is too much for one suggestion."));
        return;
    }
    QJsonArray items;
    for (const PackChange& change : changes)
        items.append(change.json());
    QJsonObject body{ { str("items"), items }, { str("why"), why } };
    if (!ends.isEmpty())
        body.insert(str("ends"), ends);
    body.insert(str("key"), keyFor(one->id, body));
    call("POST", QStringLiteral("/packs/%1/changes").arg(one->id), body, share, str("suggest"));
}

void PackCrew::takeBack(const QString& share, int number)
{
    if (const Pack* one = packOf(share))
        call("DELETE", QStringLiteral("/packs/%1/changes/%2").arg(one->id).arg(number), {}, share, str("takeBack"));
}

// ---------------------------------------------------------------------------
// The owner's answers

void PackCrew::decline(const QString& share, const QVariantList& picks)
{
    const Pack* one = packOf(share);
    if (!one || !one->mine)
        return;
    QJsonArray answers;
    for (const QVariant& value : picks) {
        const QVariantMap pick = value.toMap();
        answers.append(QJsonObject{ { str("n"), pick.value(str("n")).toInt() }, { str("items"), QJsonArray::fromVariantList(pick.value(str("items")).toList()) }, { str("yes"), false } });
    }
    call("POST", QStringLiteral("/packs/%1/answer").arg(one->id), { { str("answers"), answers } }, share, str("decline"));
}

void PackCrew::choose(const QString& share, int number, int index)
{
    const Pack* one = packOf(share);
    if (!one || !one->mine)
        return;
    if (busy()) {
        emit told(share, str("take"), tr("Portal is still putting changes into another pack. Try again when it is done."));
        return;
    }
    QList<Wish> wishes;
    for (const Set& set : one->sets) {
        for (const auto& [at, change] : set.items) {
            if (set.test.isEmpty() && change.is == PackChange::Is::Open)
                wishes.append({ set.n, at, set.by, change });
        }
    }
    QVariantList others;
    bool there = false;
    for (const QList<Wish>& group : clashes(wishes)) {
        const bool right = std::any_of(group.cbegin(), group.cend(), [&](const Wish& wish) { return wish.set == number && wish.index == index; });
        there = there || right;
        for (const Wish& wish : group) {
            if (right && (wish.set != number || wish.index != index))
                others.append(QVariantMap{ { str("n"), wish.set }, { str("items"), QVariantList{ wish.index } } });
        }
    }
    if (!there)
        return;
    take(share, { QVariantMap{ { str("n"), number }, { str("items"), QVariantList{ index } } } });
    // Not before the chosen one is in: a no cannot be taken back.
    if (busy() && m_work.share == share)
        m_work.others = others;
}

void PackCrew::keepLive(const QString& share)
{
    const Pack* one = packOf(share);
    if (!one || !one->mine || one->sets.isEmpty())
        return;
    // Sending the earlier version once more doesn't ask again for what was just taken back.
    if (m_work.share == share)
        m_work.stopLive = 0;
    call("PUT", QStringLiteral("/packs/%1/live/%2").arg(one->id).arg(one->sets.constLast().n), { { str("version"), 0 } }, share, str("keep"));
}

void PackCrew::takeLive(const QString& share)
{
    const Pack* one = packOf(share);
    if (!one)
        return;
    QVariantList picks;
    for (const Set& set : one->sets) {
        QVariantList items;
        for (const auto& [index, change] : set.items) {
            if (change.is == PackChange::Is::Live)
                items.append(index);
        }
        if (!items.isEmpty())
            picks.append(QVariantMap{ { str("n"), set.n }, { str("items"), items } });
    }
    take(share, picks);
}

void PackCrew::take(const QString& share, const QVariantList& picks)
{
    const Pack* one = packOf(share);
    SharedPack* shared = pack(share);
    if (!one || !one->mine || !shared)
        return;
    QList<PackChange> changes;
    for (const QVariant& value : picks) {
        const QVariantMap pick = value.toMap();
        const auto set = std::find_if(one->sets.cbegin(), one->sets.cend(), [n = pick.value(str("n")).toInt()](const Set& it) { return it.n == n; });
        if (set == one->sets.cend())
            continue;
        const QVariantList wanted = pick.value(str("items")).toList();
        for (const auto& [index, change] : set->items) {
            if ((change.is == PackChange::Is::Open || change.is == PackChange::Is::Live) && wanted.contains(index))
                changes.append(change);
        }
    }
    if (!changes.isEmpty())
        begin(share, shared->instanceId(), changes, std::nullopt);
}

QVariantMap PackCrew::work() const
{
    const InstanceItem* item = m_library->itemFor(m_work.instanceId);
    return { { str("share"), m_work.share },   { str("instanceId"), m_work.instanceId }, { str("name"), item ? item->name() : QString() }, { str("phase"), m_work.phase },
             { str("stage"), m_work.stage },   { str("progress"), m_work.progress },     { str("problem"), m_work.problem },               { str("troubles"), m_work.troubles },
             { str("unchecked"), m_work.unchecked },   { str("again"), m_work.again }, { str("test"), m_work.note.has_value() }, { str("count"), static_cast<int>(m_work.changes.size()) } };
}

void PackCrew::phase(const QString& phase, const QString& stage, double progress)
{
    m_work.phase = phase;
    m_work.stage = stage;
    m_work.progress = progress;
    emit workChanged();
}

void PackCrew::stop(const QString& problem, bool again)
{
    ++m_turn;
    if (m_job)
        m_job->disconnect(this);
    m_job = nullptr;
    m_work.problem = problem;
    m_work.again = again;
    phase(str("failed"));
    if (m_work.onlyHere)
        emit told(m_work.share, str("right"), problem);
}

void PackCrew::dismiss()
{
    if (m_work.phase == QLatin1String("failed") || m_work.phase == QLatin1String("done") || m_work.phase == QLatin1String("trouble")) {
        m_work = {};
        m_held.reset();
        emit workChanged();
    }
}

void PackCrew::begin(const QString& share, const QString& instanceId, const QList<PackChange>& changes, const std::optional<Note>& note, bool onlyHere, int stopLive)
{
    if (busy()) {
        emit told(share, note ? str("bring") : onlyHere ? str("right") : str("take"), tr("Portal is still putting changes into another pack. Try again when it is done."));
        return;
    }
    ++m_turn;
    m_work = {};
    m_work.share = share;
    m_work.instanceId = instanceId;
    m_work.changes = folded(changes);
    m_work.note = note;
    m_work.onlyHere = onlyHere;
    m_work.stopLive = stopLive;
    m_held.reset();
    const BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
    if (!instance)
        return stop(tr("The instance is no longer in your library."));
    if (instance->isRunning())
        return stop(tr("%1 is running. Close it, then try again.").arg(instance->name()));
    phase(str("looking"), tr("Checking the current files"));
    scan(instanceId, [this, turn = m_turn](bool ok, const PackNow& now) {
        if (turn != m_turn)
            return;
        if (!ok)
            return stop(tr("Modrinth could not be reached, so nothing was changed."));
        findFiles(now);
    });
}

// Which files have to come, and where from. Only what Modrinth lists for everybody, and only the very bytes that were
// suggested.
void PackCrew::findFiles(const PackNow& now)
{
    QList<PortalAccount::WorldMod> wanted;
    for (const PackChange& change : std::as_const(m_work.changes)) {
        if (change.what == PackChange::Do::Loader) {
            if (change.loader != now.loader)
                return stop(tr("This pack does not run on %1 any more, so nothing was changed.").arg(PortalAccount::loaderTitle(change.loader)));
            continue;
        }
        const SnapshotFile* there = fileOf(change.project, now);
        if (change.what == PackChange::Do::Remove || (there && there->sha1 == change.sha1))
            continue;
        PortalAccount::WorldMod mod;
        mod.name = nameOf(change);
        mod.sha1 = change.sha1;
        wanted.append(mod);
    }
    if (wanted.isEmpty())
        return fill(now, {});
    phase(str("getting"), tr("Finding the files"));
    delete m_find;
    m_find = new Discovery::WorldModsFind(
        wanted,
        [this, turn = m_turn, now](const QList<Discovery::WorldMatch>& found) {
            if (m_find)
                m_find->deleteLater();
            m_find = nullptr;
            if (turn == m_turn)
                fill(now, found);
        },
        this);
    m_find->start();
}

void PackCrew::fill(const PackNow& now, const QList<Discovery::WorldMatch>& found)
{
    auto* instance = dynamic_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(m_work.instanceId));
    if (!instance)
        return stop(tr("The instance is no longer in your library."));
    const auto folderOf = [&](const QString& type) { return type == QLatin1String("mod") ? instance->modsRoot() : type == QLatin1String("shader") ? instance->shaderPacksDir() : instance->resourcePacksDir(); };
    QList<Discovery::InstallStep> steps;
    QList<Discovery::FilesTask::Wake> rest;
    QStringList missing;
    bool unsure = false;
    for (const PackChange& change : std::as_const(m_work.changes)) {
        if (change.what == PackChange::Do::Loader)
            continue;
        const SnapshotFile* there = fileOf(change.project, now);
        const QString file = there ? there->rel.section(QLatin1Char('/'), -1) : QString();
        if (change.what == PackChange::Do::Remove) {
            // Switched off, not thrown away: it is out of the pack like that, and one press brings it back.
            if (there)
                rest.append({ folderOf(change.type), file, nameOf(change) });
            continue;
        }
        if (there && there->sha1 == change.sha1)
            continue;
        const auto match = std::find_if(found.cbegin(), found.cend(), [&](const Discovery::WorldMatch& one) { return one.mod.sha1 == change.sha1; });
        // The sum decides which file it is. That it belongs to the project that was named is what the player said yes to.
        const bool right = match != found.cend() && match->where == Discovery::WorldMatch::Where::Modrinth && match->pack.addonId.toString() == change.project &&
                           match->version.fileId.toString() == change.version;
        if (!right) {
            unsure = unsure || (match != found.cend() && match->where == Discovery::WorldMatch::Where::Unknown);
            missing.append(nameOf(change));
            continue;
        }
        Discovery::InstallStep step;
        step.pack = match->pack;
        step.version = match->version;
        step.folder = folderOf(change.type);
        step.indexDir = QDir(step.folder).filePath(str(".index"));
        step.title = nameOf(change);
        step.previousFile = file;
        steps.append(step);
    }
    if (!missing.isEmpty()) {
        return stop(unsure ? tr("Modrinth could not be reached, so nothing was changed.")
                           : tr("Modrinth does not offer this any more, so nothing was changed: %1.").arg(missing.join(str(", "))));
    }
    if (steps.isEmpty() && rest.isEmpty())
        return moveLoader();
    Discover* discover = Discover::ensure(m_library, m_app, m_library->parent());
    m_job = discover ? qobject_cast<DiscoverJob*>(discover->addGiven(steps, {}, rest, m_work.instanceId, tr("Changes to %1").arg(instance->name()))) : nullptr;
    if (!m_job)
        return stop(tr("It could not be added to the install queue."));
    connect(m_job, &DiscoverJob::changed, this, &PackCrew::watch);
    connect(m_job, &DiscoverJob::phaseChanged, this, &PackCrew::watch);
    connect(m_job, &QObject::destroyed, this, [this, turn = m_turn] {
        if (turn == m_turn && m_work.phase == QLatin1String("getting"))
            stop(tr("The download was stopped, so nothing was changed."));
    });
    watch();
}

void PackCrew::watch()
{
    if (!m_job || m_work.phase != QLatin1String("getting"))
        return;
    const QString now = m_job->phase();
    if (now == QLatin1String("done")) {
        m_job->disconnect(this);
        m_job = nullptr;
        m_touched = true;
        moveLoader();
    } else if (now == QLatin1String("failed")) {
        stop(m_job->error().isEmpty() ? tr("The download did not finish, so nothing was changed.") : m_job->error());
    } else {
        phase(str("getting"), m_job->stage(), m_job->progress());
    }
}

// The loader comes from the launcher's own list. A version it doesn't know is not taken, whatever was suggested.
void PackCrew::moveLoader()
{
    const auto change = std::find_if(m_work.changes.cbegin(), m_work.changes.cend(), [](const PackChange& one) { return one.what == PackChange::Do::Loader; });
    if (change == m_work.changes.cend())
        return check();
    const QString name = PortalAccount::loaderTitle(change->loader);
    const QString uid = Catalog::loaderUid(name);
    phase(str("getting"), tr("Changing %1 to %2").arg(name, change->version), 1);
    const auto move = [this, turn = m_turn, uid, name, version = change->version] {
        if (turn != m_turn)
            return;
        auto* instance = dynamic_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(m_work.instanceId));
        PackProfile* profile = instance ? instance->getPackProfile() : nullptr;
        if (profile && !profile->isLoaded())
            (void)profile->reload(Net::Mode::Offline);
        if (uid.isEmpty() || !APPLICATION->metadataIndex()->get(uid)->hasVersion(version))
            return stop(tr("%1 %2 is not in Portal's version list, or the list could not be loaded. The mods were already changed, but nothing was sent to your friends.").arg(name, version));
        if (!profile || !profile->getComponent(uid) || !profile->setComponentVersion(uid, version, true))
            return stop(tr("%1 could not be changed to %2. The mods were already changed, but nothing was sent to your friends.").arg(name, version));
        profile->saveNow();
        m_touched = true;
        check();
    };
    const Meta::VersionList::Ptr list = APPLICATION->metadataIndex()->get(uid);
    const Task::Ptr task = list->isLoaded() ? nullptr : list->getLoadTask();
    if (!task)
        return move();
    connect(task.get(), &Task::finished, this, [task, move] { move(); }, Qt::QueuedConnection);
    if (!task->isRunning())
        task->start();
}

// Would it still start? Asked of the files as they are now, before anybody else gets them.
void PackCrew::check()
{
    const InstanceItem* item = m_library->itemFor(m_work.instanceId);
    MinecraftInstance* instance = item ? item->instance() : nullptr;
    if (!instance)
        return stop(tr("The instance is no longer in your library."));
    phase(str("checking"), tr("Checking that it still starts"), 1);
    (void)QtConcurrent::run([id = m_work.instanceId, mods = instance->modsRoot(), game = instance->gameRoot(), facts = gameFactsOf(item)] { return modTroubles(id, mods, game, facts, {}); })
        .then(this, [this, turn = m_turn](const ModTroubles& found) {
            if (turn != m_turn)
                return;
            for (const ModTrouble& one : found.list)
                m_work.troubles.append(one.title);
            if (!m_work.troubles.isEmpty() && !m_work.note && !m_work.onlyHere)
                return phase(str("trouble"));
            if (m_work.note || m_work.onlyHere)
                return finished();
            goOut();
        });
}

void PackCrew::sendAnyway()
{
    if (m_work.phase != QLatin1String("trouble"))
        return;
    if (!m_held)
        return goOut();
    const Sending next = *std::exchange(m_held, std::nullopt);
    m_work = {};
    emit workChanged();
    sendLive(next);
}

void PackCrew::sendAgain()
{
    if (m_work.phase != QLatin1String("failed") || !m_work.again)
        return;
    m_work.again = false;
    m_work.problem.clear();
    goOut();
}

void PackCrew::goOut()
{
    Sharing* packs = sharing();
    SharedPack* shared = pack(m_work.share);
    if (!packs || !shared)
        return stop(tr("This pack is not shared any more."));
    phase(str("sending"), tr("Making the new version"));
    if (const Pack* one = packOf(m_work.share); one && m_work.stopLive > 0) {
        // They count up to that version and not over it, so nobody loses anything should it never get there.
        Service::get()->call(this, "PUT", QStringLiteral("/packs/%1/live/%2").arg(one->id).arg(m_work.stopLive), { { str("version"), std::max(0, shared->version()) + 1 } }, [this, turn = m_turn](const Reply& reply) {
            if (turn != m_turn)
                return;
            if (reply.status == 409)
                return stop(tr("There's a newer version of this pack than yours, so nothing was sent to your friends. Get that version first, then go back."));
            // Without this their changes would lie over the earlier version.
            if (!reply.ok && reply.status != 404)
                return stop(tr("Portal did not answer, so nothing was sent to your friends. Your own copy is already back at the earlier version. Send it again in a moment."), true);
            m_work.stopLive = 0;
            goOut();
        });
        return;
    }
    // What it says while it works is the pack's own.
    disconnect(shared, nullptr, this, nullptr);
    connect(shared, &SharedPack::progressChanged, this, [this, shared, turn = m_turn] {
        if (turn == m_turn && m_work.phase == QLatin1String("sending") && !shared->busy().isEmpty())
            phase(str("sending"), shared->stage(), shared->progress());
    });
    if (m_work.backTo > 0)
        m_wentBack.insert(m_work.share, { m_work.backTo, std::max(0, shared->version()), 0 });
    else
        m_wentBack.remove(m_work.share);
    packs->push(shared);
    if (shared->busy().isEmpty() && m_work.phase == QLatin1String("sending"))
        stop(tr("The changes are in your instance. Sign in to Modrinth to send them to your friends."), true);
}

void PackCrew::finished()
{
    if (m_work.note) {
        const QString root = rootOf(m_work.instanceId);
        if (!writeNote(root, *m_work.note))
            return stop(tr("The changes are in, but Portal could not save that. Check that the drive has room, then get them again."));
        m_tests.remove(m_work.instanceId);
        NoticeCentre::settle(str("crew.test.") + m_work.instanceId);
    }
    if (m_work.onlyHere) {
        const InstanceItem* item = m_library->itemFor(m_work.instanceId);
        const QString game = item && item->instance() ? item->instance()->gameRoot() + QLatin1Char('/') : QString();
        const auto turn = [&](const QStringList& files, const QString& from, const QString& to) {
            return std::all_of(files.cbegin(), files.cend(), [&](const QString& rel) {
                if (!QFile::exists(game + rel + from))
                    return true;
                if (QFile::exists(game + rel + to) || !QFile::rename(game + rel + from, game + rel + to))
                    return false;
                m_touched = true;
                return true;
            });
        };
        if (game.isEmpty() || !turn(m_work.on, str(".disabled"), {}) || !turn(m_work.off, {}, str(".disabled")))
            return stop(tr("Not every file could be switched. Another program may have one open; try again in a moment."));
    }
    if (const QVariantList others = std::exchange(m_work.others, {}); !others.isEmpty())
        decline(m_work.share, others);
    ++m_revision;
    phase(str("done"));
    emit changed();
    if (m_work.onlyHere)
        emit told(m_work.share, str("right"), {});
}

// A version went out, with or without this. What of the suggestions it holds is read off the version itself.
void PackCrew::sent(const QString& share, int version, bool beforeKnown, const PackNow& before, const PackNow& after)
{
    const Pack* one = packOf(share);
    if (!one || !one->mine || version <= 0)
        return;
    if (!beforeKnown && version > 1)
        return noteVersion(share, version);
    m_noted.insert(share + QLatin1Char(' ') + QString::number(version));
    QJsonArray answers;
    QStringList theirs;
    // Of several one after the other the version holds the last, and the ones before it went in with that.
    QStringList reached;
    for (const Set& set : one->sets) {
        for (const auto& item : set.items) {
            if (set.test.isEmpty() && item.second.is == PackChange::Is::Live && howItStands(item.second, after) == Stands::Done)
                reached.append(item.second.subject());
        }
    }
    for (const Set& set : one->sets) {
        if (!set.test.isEmpty())
            continue;
        QJsonArray in;
        QJsonArray out;
        for (const auto& [index, change] : set.items) {
            const bool live = change.is == PackChange::Is::Live;
            if (change.is != PackChange::Is::Open && !live)
                continue;
            const Stands stands = howItStands(change, after);
            const bool over = live && change.until > 0 && change.until <= version;
            if (stands == Stands::Done || (live && !over && reached.contains(change.subject()))) {
                in.append(index);
                theirs.append(change.subject());
            } else if (live && (over || stands == Stands::Differs)) {
                // The version has something else there, or the owner went back with it, and their word counts.
                out.append(index);
            }
        }
        if (!in.isEmpty())
            answers.append(QJsonObject{ { str("n"), set.n }, { str("items"), in }, { str("yes"), true } });
        if (!out.isEmpty())
            answers.append(QJsonObject{ { str("n"), set.n }, { str("items"), out }, { str("yes"), false } });
    }
    const int backTo = wentBackTo(share, version);
    // The answers first; of the owner's own, as many calls as it takes.
    QList<QJsonObject> bodies;
    if (!answers.isEmpty())
        bodies.append({ { str("answers"), answers }, { str("version"), version } });
    QJsonArray own;
    const auto part = [&] {
        if (!own.isEmpty())
            bodies.append({ { str("answers"), QJsonArray() }, { str("version"), version }, { str("own"), std::exchange(own, {}) }, { str("back"), backTo } });
    };
    if (beforeKnown) {
        // Always in the same order: said twice, it has to be the same.
        QList<PackChange> all = packDifference(before, after).changes;
        std::sort(all.begin(), all.end(), [](const PackChange& a, const PackChange& b) { return a.subject() < b.subject(); });
        for (const PackChange& change : std::as_const(all)) {
            if (theirs.contains(change.subject()))
                continue;
            own.append(change.json());
            if (own.size() == kAtOnce)
                part();
        }
    }
    part();
    answer(one->id, bodies);
}

void PackCrew::answer(const QString& list, const QList<QJsonObject>& bodies, int tries)
{
    if (bodies.isEmpty())
        return;
    Service::get()->call(this, "POST", QStringLiteral("/packs/%1/answer").arg(list), bodies.constFirst(), [this, list, bodies, tries](const Reply& reply) {
        if (reply.ok)
            return answer(list, bodies.mid(1));
        // The same said twice changes nothing, so an answer that got lost is no harm.
        if ((reply.status == 0 || reply.status == 429 || reply.status >= 500) && tries < 5)
            QTimer::singleShot(std::chrono::seconds(5) * (1 << (2 * tries)), this, [this, list, bodies, tries] { answer(list, bodies, tries + 1); });
    });
}

// Which version the owner went back to with this one. Reading what is in it can take longer than sending it did.
int PackCrew::wentBackTo(const QString& share, int version)
{
    const auto went = m_wentBack.find(share);
    if (went == m_wentBack.end() || version <= went->over)
        return 0;
    if (went->as == 0)
        went->as = version;
    return went->as == version ? went->to : 0;
}

void PackCrew::noteVersion(const QString& share, int version)
{
    const QString key = share + QLatin1Char(' ') + QString::number(version);
    if (version < 2 || m_noted.contains(key))
        return;
    m_noting.insert(key);
    m_noted.insert(key);
    const auto failed = [this, key] {
        m_noting.remove(key);
        m_noted.remove(key);
    };
    (void)wentBackTo(share, version);
    versionBefore(share, version - 1, 4, [this, share, version, key, failed](const Version& before) {
        if (!before.problem.isEmpty())
            return failed();
        versionOf(share, version, {}, [this, share, version, key, failed, before](const Version& after) {
            if (!after.problem.isEmpty())
                return failed();
            m_noting.remove(key);
            sent(share, version, true, before.what, after.what);
        });
    });
}

// The newest version up to this one that went out completely: nobody ever had one whose push broke off.
void PackCrew::versionBefore(const QString& share, int number, int tries, const std::function<void(const Version&)>& then)
{
    versionOf(share, number, {}, [this, share, number, tries, then](const Version& version) {
        if (version.broken && number > 1 && tries > 0)
            return versionBefore(share, number - 1, tries - 1, then);
        then(version);
    });
}

// ---------------------------------------------------------------------------
// Test versions

std::optional<PackCrew::Note> PackCrew::readNote(const QString& instanceRoot)
{
    QFile file(ModrinthShared::testNotePath(instanceRoot));
    if (instanceRoot.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > kBiggestNote)
        return std::nullopt;
    const QJsonObject from = QJsonDocument::fromJson(file.readAll()).object();
    Note out;
    out.list = from.value(str("list")).toString();
    out.test = from.value(str("test")).toString();
    out.share = from.value(str("share")).toString();
    if (!isWord(out.list) || !isWord(out.test) || !isWord(out.share))
        return std::nullopt;
    out.name = from.value(str("name")).toString();
    out.packName = from.value(str("packName")).toString();
    out.last = from.value(str("last")).toInt(-1);
    out.then = readNow(from.value(str("then")).toObject());
    return out;
}

QByteArray PackCrew::noteText(const Note& note)
{
    const QJsonObject out{ { str("list"), note.list }, { str("test"), note.test },         { str("share"), note.share }, { str("name"), note.name },
                           { str("packName"), note.packName }, { str("last"), note.last }, { str("then"), nowJson(note.then) } };
    return QJsonDocument(out).toJson(QJsonDocument::Compact);
}

bool PackCrew::writeNote(const QString& instanceRoot, const Note& note)
{
    QSaveFile file(ModrinthShared::testNotePath(instanceRoot));
    return !instanceRoot.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(noteText(note)) > 0 && file.commit();
}

const PackCrew::Note& PackCrew::noteOf(const QString& instanceId) const
{
    const auto known = m_tests.constFind(instanceId);
    if (known != m_tests.cend())
        return *known;
    return *m_tests.insert(instanceId, readNote(rootOf(instanceId)).value_or(Note{}));
}

QVariantMap PackCrew::testOf(const QString& instanceId) const
{
    const Note& note = noteOf(instanceId);
    if (note.test.isEmpty())
        return {};
    const auto list = m_packs.constFind(note.list);
    const bool known = list != m_packs.cend() && list->read;
    bool there = false;
    int newest = 0;
    QList<PackChange> news;
    QVariantList from;
    if (known) {
        there = std::any_of(list->tests.cbegin(), list->tests.cend(), [&](const Test& test) { return test.id == note.test; });
        for (const Set& set : list->sets) {
            if (set.test != note.test)
                continue;
            newest = std::max(newest, set.n);
            // One's own went in by hand before it was sent.
            if (set.n <= note.last || (!set.who.isEmpty() && set.who == Service::get()->id() && holds(note.then, set)))
                continue;
            QVariantList items;
            for (const auto& item : set.items) {
                news.append(item.second);
                items.append(changeMap(item.second));
            }
            from.append(QVariantMap{ { str("n"), set.n }, { str("by"), set.by }, { str("me"), !set.who.isEmpty() && set.who == Service::get()->id() }, { str("why"), set.why }, { str("items"), items } });
        }
    }
    const QString me = Service::available() ? Service::get()->id() : QString();
    const bool maker = known && !me.isEmpty() && std::any_of(list->tests.cbegin(), list->tests.cend(), [&](const Test& test) { return test.id == note.test && test.who == me; });
    return { { str("test"), note.test },
             { str("list"), note.list },
             { str("share"), note.share },
             { str("name"), note.name },
             { str("packName"), note.packName },
             { str("known"), known },
             { str("over"), known && !there },
             // Those who look after the pack can put more into the test.
             // Others get what is put in here, so not everybody who may suggest can.
             { str("mayAdd"), known && list->inside && (list->mine || list->change || maker) },
             { str("from"), from },
             { str("news"), static_cast<int>(folded(news).size()) },
             { str("newest"), newest } };
}

bool PackCrew::holds(const PackNow& now, const Set& set)
{
    return std::all_of(set.items.cbegin(), set.items.cend(), [&](const auto& item) { return howItStands(item.second, now) == Stands::Done; });
}

void PackCrew::startTest(const QString& share, const QString& name, const QStringList& only)
{
    const QString called = name.simplified().left(60);
    const SharedPack* shared = pack(share);
    if (!shared || called.isEmpty())
        return;
    Note note;
    note.share = share;
    note.test = newWord();
    note.name = called;
    note.packName = shared->name();
    withList(share, str("test"), [this, share, note, only, base = std::max(0, shared->version())](const QString& list) {
        Note made = note;
        made.list = list;
        QJsonObject body{ { str("name"), note.name }, { str("base"), base } };
        if (!only.isEmpty())
            body.insert(str("only"), QJsonArray::fromStringList(only));
        call("PUT", QStringLiteral("/packs/%1/tests/%2").arg(list, note.test), body, share, str("test"), [this, made] {
            lookAt(made.list);
            makeTest(made);
        });
    });
}

void PackCrew::tryTest(const QString& share, const QString& test)
{
    for (const InstanceItem* item : m_library->instances()) {
        if (noteOf(item->instanceId()).test == test) {
            emit instanceWanted(item->instanceId());
            return;
        }
    }
    const Pack* one = packOf(share);
    const SharedPack* shared = pack(share);
    if (!one || !shared)
        return;
    const auto it = std::find_if(one->tests.cbegin(), one->tests.cend(), [&](const Test& there) { return there.id == test; });
    if (it == one->tests.cend())
        return;
    Note note;
    note.list = one->id;
    note.test = test;
    note.share = share;
    note.name = it->name;
    note.packName = shared->name();
    for (const Set& set : one->sets) {
        if (set.test == test)
            note.shown = std::max(note.shown, set.n);
    }
    makeTest(note);
}

// A copy of the pack with its settings and without its worlds, so nothing that is tried reaches either.
void PackCrew::makeTest(const Note& note)
{
    const SharedPack* shared = pack(note.share);
    if (!shared || m_library->creating() || m_trying || m_planned) {
        emit told(note.share, str("test"), tr("Another instance is being made. Try again when it is done."));
        return;
    }
    m_planned = true;
    // Measured against the pack, not against this copy of it: what is different here already is seen in the test too.
    asShared(note.share, [this, note, instanceId = shared->instanceId()](const QString& problem, const PackNow& now) {
        m_planned = false;
        if (!problem.isEmpty() || m_library->creating()) {
            emit told(note.share, str("test"), problem.isEmpty() ? tr("Another instance is being made. Try again when it is done.") : problem);
            return;
        }
        // Only from here on is the next instance that gets ready the one for it.
        m_trying = note;
        m_trying->then = now;
        m_library->create({ { str("from"), str("instance") }, { str("sourceId"), instanceId }, { str("name"), tr("%1 (%2)").arg(note.packName, note.name) }, { str("copyWorlds"), false }, { str("testNote"), noteText(*m_trying) } });
    });
}

void PackCrew::finishTry(InstanceItem* item)
{
    const auto note = std::exchange(m_trying, std::nullopt);
    if (!note || !item)
        return;
    m_tests.remove(item->instanceId());
    ++m_revision;
    emit changed();
    emit told(note->share, str("test"), {});
    bring(item->instanceId(), note->shown);
}

void PackCrew::bring(const QString& instanceId, int upTo)
{
    const QString root = rootOf(instanceId);
    const auto note = readNote(root);
    if (!note)
        return;
    const auto list = m_packs.constFind(note->list);
    if (list == m_packs.cend() || !list->read)
        return;
    Note next = *note;
    QList<PackChange> changes;
    for (const Set& set : list->sets) {
        if (set.test != note->test || set.n > upTo)
            continue;
        next.last = std::max(next.last, set.n);
        if (set.n <= note->last || holds(note->then, set))
            continue;
        for (const auto& item : set.items) {
            changes.append(item.second);
            apply(item.second, &next.then);
        }
    }
    if (changes.isEmpty()) {
        if (next.last != note->last && writeNote(root, next))
            m_tests.remove(instanceId);
        return;
    }
    begin(note->share, instanceId, changes, next);
}

void PackCrew::testIntoPack(const QString& share, const QString& test)
{
    const Pack* one = packOf(share);
    if (!one)
        return;
    QList<PackChange> all;
    for (const Set& set : one->sets) {
        if (set.test != test)
            continue;
        for (const auto& item : set.items)
            all.append(item.second);
    }
    const QList<PackChange> changes = folded(all);
    const auto name = std::find_if(one->tests.cbegin(), one->tests.cend(), [&](const Test& it) { return it.id == test; });
    if (changes.isEmpty() || name == one->tests.cend()) {
        emit told(share, str("suggest"), tr("Nothing is different in this test yet."));
        return;
    }
    wish(share, changes, name->name, test);
}

void PackCrew::dropTest(const QString& share, const QString& test)
{
    if (const Pack* one = packOf(share); one && isWord(test))
        call("DELETE", QStringLiteral("/packs/%1/tests/%2").arg(one->id, test), {}, share, str("drop"));
}

void PackCrew::lab(const QVariantMap& command)
{
#ifdef LAUNCHER_UI_DRIVER
    m_lab = true;
    if (command.contains(str("pack"))) {
        const QJsonObject body = QJsonObject::fromVariantMap(command.value(str("pack")).toMap());
        read(body.value(str("id")).toString(), body);
    }
    if (command.contains(str("now")))
        m_now.insert(command.value(str("share")).toString(), readNow(QJsonObject::fromVariantMap(command.value(str("now")).toMap())));
    for (const auto& [key, into] : { std::pair{ str("titles"), &m_titles }, std::pair{ str("numbers"), &m_numbers } }) {
        const QVariantMap names = command.value(key).toMap();
        for (auto it = names.cbegin(); it != names.cend(); ++it)
            into->insert(it.key(), it.value().toString());
    }
    if (command.contains(str("work"))) {
        const QVariantMap work = command.value(str("work")).toMap();
        m_work.share = work.value(str("share")).toString();
        m_work.instanceId = work.value(str("instanceId")).toString();
        m_work.problem = work.value(str("problem")).toString();
        m_work.troubles = work.value(str("troubles")).toStringList();
        phase(work.value(str("phase")).toString(), work.value(str("stage")).toString(), work.value(str("progress")).toDouble());
    }
    ++m_revision;
    emit changed();
    // What one's own instance would show, and somebody who was quicker.
    if (command.contains(str("compared")))
        emit compared(command.value(str("instanceId")).toString(), command.value(str("compared")).toMap());
    if (command.contains(str("clash")))
        emit clashed(command.value(str("share")).toString(), command.value(str("clash")).toList());
#else
    Q_UNUSED(command)
#endif
}

}  // namespace Portal
