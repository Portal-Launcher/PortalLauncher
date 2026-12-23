// SPDX-License-Identifier: GPL-3.0-only
#include "PackShelf.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSysInfo>
#include <QUuid>
#include <QtConcurrent>

#include <algorithm>

#include "Application.h"
#include "InstanceList.h"
#include "TogetherBackend.h"
#include "minecraft/MinecraftInstance.h"
#include "modplatform/modrinth/ModrinthPackExportTask.h"
#include "portalaccount/Later.h"
#include "portalaccount/SavedPacks.h"
#include "portalaccount/Service.h"
#include "portalaccount/Worlds.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

using PortalAccount::Service;
namespace SavedPacks = PortalAccount::SavedPacks;

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

// Inside these folders is what a pack is made of; everything else stays on the PC.
const QStringList& packFolders()
{
    static const QStringList folders{ str("mods"), str("resourcepacks"), str("shaderpacks") };
    return folders;
}

qint64 nowMs()
{
    return QDateTime::currentMSecsSinceEpoch();
}

MinecraftInstance* instanceOf(const QString& id)
{
    return APPLICATION->instances() ? APPLICATION->instances()->getInstanceById(id) : nullptr;
}

QJsonObject noteOf(const char* name)
{
    return Service::get()->box().note(Service::get()->id(), str(name)).toObject();
}

void setNoteOf(const char* name, const QJsonObject& value)
{
    Service::get()->box().setNote(Service::get()->id(), str(name), value.isEmpty() ? QJsonValue() : QJsonValue(value));
}

// Read on a worker: the names and sizes of what an instance is made of.
QStringList filesOf(const QString& gameRoot)
{
    QStringList out;
    const QDir root(gameRoot);
    for (const QString& folder : packFolders()) {
        QDirIterator it(root.filePath(folder), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            // Portal's own notes on the mods, which change without the mods changing.
            if (it.filePath().contains(QLatin1String("/.index/")))
                continue;
            out.append(root.relativeFilePath(it.filePath()) + QLatin1Char(' ') + QString::number(it.fileInfo().size()));
        }
    }
    return out;
}

}  // namespace

PackShelf* PackShelf::get()
{
    static PackShelf* one = new PackShelf(Service::get());
    return one;
}

void PackShelf::start()
{
    if (Service::available())
        get();
}

PackShelf::PackShelf(QObject* parent) : QObject(parent)
{
    // Not while the launcher is opening, and then now and then: most looks find nothing to do and ask nobody anything.
    m_clock.setSingleShot(true);
    connect(&m_clock, &QTimer::timeout, this, [this] {
        m_clock.start(60 * 60 * 1000);
        round();
    });
    m_clock.start(10 * 60 * 1000);
    connect(Service::get(), &Service::stateChanged, this, &PackShelf::changed);
}

QJsonObject PackShelf::all()
{
    return Service::get()->signedIn() ? noteOf("packs:all") : QJsonObject();
}

QJsonObject PackShelf::here()
{
    return Service::get()->signedIn() ? noteOf("packs:here") : QJsonObject();
}

void PackShelf::takeIn(const QJsonObject& changed)
{
    if (!Service::get()->signedIn())
        return;
    QJsonObject entries = all();
    for (auto it = changed.begin(); it != changed.end(); ++it)
        entries.insert(it.key(), it.value());
    setNoteOf("packs:all", entries);
    emit get()->changed();
}

void PackShelf::store(const QJsonObject& entries)
{
    if (entries.isEmpty())
        return;
    takeIn(entries);
    // The files nothing points at any more are tidied once the account has this list and this PC has every other PC's.
    Together::kept(str("packs"));
}

bool PackShelf::full()
{
    return Service::available() && Service::get()->signedIn() && !noteOf("packs:full").isEmpty();
}

// ---- one instance -----------------------------------------------------------

void PackShelf::save(const QString& instanceId, const std::function<void(const Saved&)>& then)
{
    m_byHand = true;
    make(instanceId, true, [this, then](const Made& made) {
        m_byHand = false;
        Saved out;
        out.ok = made.error.isEmpty();
        out.why = made.error;
        out.name = made.entry.value(str("name")).toString();
        out.leftOut = static_cast<int>(made.entry.value(str("left")).toArray().size());
        if (out.ok) {
            setNoteOf("packs:full", {});
            store({ { made.key, made.entry } });
        }
        then(out);
    });
}

void PackShelf::make(const QString& instanceId, bool byHand, const std::function<void(const Made&)>& then)
{
    MinecraftInstance* instance = instanceOf(instanceId);
    if (!Service::get()->signedIn() || !instance || busy()) {
        then({ {}, {}, busy() ? tr("Another instance is being saved. Try again in a moment.") : tr("What it is made of could not be read."), false });
        return;
    }
    const QDir root(instance->gameRoot());
    const auto leaveOut = [root](const QFileInfo& info) { return !packFolders().contains(root.relativeFilePath(info.absoluteFilePath()).section(QLatin1Char('/'), 0, 0)); };
    // The account keeps the list of what the pack is made of, not the files: no archive is written for it.
    auto* task = new ModrinthPackExportTask(PortalAccount::gameOf(instance).name, str("1"), QString(), false, instance, QString(), leaveOut);
    task->setIndexOnly(true);
    task->setFolders(packFolders());
    m_task = task;
    // Whose save this is travels with it: another account may be switched to meanwhile.
    const QString account = Service::get()->id();
    connect(task, &Task::succeeded, this, [this, task, instanceId, byHand, account, then] {
        task->deleteLater();
        m_task.clear();
        send(instanceId, byHand, account, task->index(), task->leftOut(), then);
    });
    connect(task, &Task::failed, this, [this, task, then](const QString& reason) {
        task->deleteLater();
        m_task.clear();
        then({ {}, {}, reason, false });
    });
    connect(task, &Task::aborted, this, [this, task, then] {
        task->deleteLater();
        m_task.clear();
        then({ {}, {}, tr("It was stopped."), false });
    });
    task->start();
}

void PackShelf::send(const QString& instanceId, bool byHand, const QString& account, const QByteArray& index, QStringList left, const std::function<void(const Made&)>& then)
{
    MinecraftInstance* instance = instanceOf(instanceId);
    Service* service = Service::get();
    const QJsonObject parsed = QJsonDocument::fromJson(index).object();
    if (!service->signedIn() || service->id() != account || !instance || parsed.isEmpty() || index.size() > 1000 * 1000) {
        then({ {}, {}, index.size() > 1000 * 1000 ? tr("Its list of files is too long to keep.") : tr("What it is made of could not be read."), false });
        return;
    }
    // The same instance saved again replaces its earlier list.
    const QJsonObject mine = here();
    QString key;
    for (auto it = mine.begin(); it != mine.end(); ++it) {
        if (it.value().toString() == instanceId)
            key = it.key();
    }
    const QString blob = QString::fromLatin1(QCryptographicHash::hash(index, QCryptographicHash::Sha256).toHex());
    const QJsonObject entries = all();
    if (!byHand) {
        // The very same list is there already, from the PC this instance was fetched from: once is enough.
        for (auto it = entries.begin(); it != entries.end(); ++it) {
            if (it.value().toObject().value(str("blob")).toString() == blob && it.key() != key) {
                then({});
                return;
            }
        }
        if (SavedPacks::roomTaken(entries) + SavedPacks::roomTaken(m_made) + index.size() > SavedPacks::kRoom) {
            then({ {}, {}, tr("There is no room for more lists on your account."), true });
            return;
        }
    }
    const PortalAccount::Game game = PortalAccount::gameOf(instance);
    left.sort(Qt::CaseInsensitive);
    left = left.mid(0, 40);
    QJsonObject entry{ { str("name"), game.name },
                       { str("minecraft"), game.minecraft },
                       { str("loader"), game.loader },
                       { str("loaderVersion"), game.loaderVersion },
                       { str("mods"), parsed.value(str("files")).toArray().size() },
                       { str("left"), QJsonArray::fromStringList(left) },
                       { str("blob"), blob },
                       { str("size"), static_cast<double>(index.size()) },
                       { str("played"), static_cast<double>(instance->lastLaunch()) },
                       { str("at"), static_cast<double>(nowMs()) },
                       { str("device"), QSysInfo::prettyProductName().left(40) } };
    // Which pack it was made from, for its picture. The version is the list's own business.
    if (game.pack.count(QLatin1Char(':')) >= 1)
        entry.insert(str("pack"), game.pack.section(QLatin1Char(':'), 0, 1));
    // What was saved by hand stays the player's, also when it is brought up to date by itself.
    const QJsonObject before = entries.value(key).toObject();
    if (!byHand && (!SavedPacks::isThere(before) || SavedPacks::isAuto(before)))
        entry.insert(str("auto"), true);
    if (key.isEmpty())
        key = QUuid::createUuid().toString(QUuid::WithoutBraces);

    const auto done = [this, account, key, instanceId, entry, then] {
        QJsonObject mine = here();
        mine.insert(key, instanceId);
        setNoteOf("packs:here", mine);
        then({ key, entry, {}, false });
    };
    if (before.value(str("blob")).toString() == blob) {
        done();
        return;
    }
    m_sending = true;
    service->send(this, "PUT", str("/files/") + blob, "application/octet-stream", index, [this, service, account, done, then](const PortalAccount::Reply& reply) {
        m_sending = false;
        if (!reply.ok || account != service->id() || !service->signedIn()) {
            then({ {}, {}, reply.message, reply.status == 413 });
            return;
        }
        done();
    });
}

// ---- by itself --------------------------------------------------------------

// Whether this is a moment to look through folders and send something nobody asked for.
bool PackShelf::quiet() const
{
    if (!Service::get()->signedIn() || !Service::get()->playingInstance().isEmpty() || busy() || m_byHand)
        return false;
    if (!APPLICATION->settings()->get("PortalKeepSettings").toBool() || PortalAccount::Later::get()->pace() != PortalAccount::Later::Pace::Normal)
        return false;
    InstanceList* list = APPLICATION->instances();
    if (!list || !list->isLoaded())
        return false;
    for (int i = 0; i < list->count(); ++i) {
        if (list->at(i)->isRunning())
            return false;
    }
    return true;
}

void PackShelf::round()
{
    if (m_inRound || !quiet())
        return;
    const qint64 now = nowMs();
    QJsonObject plan = noteOf("packs:auto");
    if (!plan.contains(str("seen"))) {
        plan.insert(str("seen"), static_cast<double>(now));
        setNoteOf("packs:auto", plan);
    }
    if (now < SavedPacks::firstRound(Service::get()->id(), static_cast<qint64>(plan.value(str("seen")).toDouble())))
        return;
    tidy();
    // Four a day, whatever the clock says about when a day begins.
    QJsonArray lately;
    for (const QJsonValue& at : plan.value(str("lately")).toArray()) {
        if (now - at.toDouble() < SavedPacks::kDay && at.toDouble() <= now)
            lately.append(at);
    }
    if (lately.size() >= SavedPacks::kADay)
        return;

    const QJsonObject marks = plan.value(str("marks")).toObject();
    const QJsonObject mine = here();
    const QJsonObject entries = all();
    QList<SavedPacks::Instance> instances;
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        MinecraftInstance* one = list->at(i);
        instances.append({ one->id(), one->lastLaunch(), one->totalTimePlayed() });
    }
    struct Look {
        QString id, root, minecraft, loader, loaderVersion, before;
    };
    QList<Look> looks;
    for (const SavedPacks::Instance& one : SavedPacks::worthSaving(instances, now)) {
        const QJsonObject mark = marks.value(one.id).toObject();
        if (now - mark.value(str("at")).toDouble() < SavedPacks::kDay)
            continue;
        // Taken off the account by the player: it stays off.
        bool off = false;
        for (auto it = mine.begin(); it != mine.end(); ++it)
            off |= it.value().toString() == one.id && entries.value(it.key()).toObject().value(str("gone")).toBool();
        if (off)
            continue;
        MinecraftInstance* instance = instanceOf(one.id);
        const PortalAccount::Game game = PortalAccount::gameOf(instance);
        if (!game.valid())
            continue;
        looks.append({ one.id, instance->gameRoot(), game.minecraft, game.loader, game.loaderVersion, mark.value(str("mark")).toString() });
    }
    if (looks.isEmpty())
        return;
    m_inRound = true;
    m_account = Service::get()->id();
    const int room = SavedPacks::kADay - static_cast<int>(lately.size());
    auto* watcher = new QFutureWatcher<QList<std::pair<QString, QString>>>(this);
    connect(watcher, &QFutureWatcher<QList<std::pair<QString, QString>>>::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_todo = watcher->result();
        m_made = {};
        m_marks = {};
        next();
    });
    watcher->setFuture(QtConcurrent::run([looks, room] {
        QList<std::pair<QString, QString>> out;
        for (const Look& one : looks) {
            const QString mark = SavedPacks::mark(filesOf(one.root), one.minecraft, one.loader, one.loaderVersion);
            if (mark != one.before)
                out.append({ one.id, mark });
            if (out.size() >= room)
                break;
        }
        return out;
    }));
}

void PackShelf::next()
{
    // Somebody started a game, switched accounts or saves one by hand: the rest is for another time.
    if (m_todo.isEmpty() || !quiet() || Service::get()->id() != m_account) {
        finishRound();
        return;
    }
    const auto [id, mark] = m_todo.takeFirst();
    make(id, false, [this, id, mark](const Made& made) {
        if (made.full) {
            setNoteOf("packs:full", { { str("at"), static_cast<double>(nowMs()) } });
            emit changed();
            m_todo.clear();
        } else if (made.error.isEmpty()) {
            m_marks.insert(id, QJsonObject{ { str("mark"), mark }, { str("at"), static_cast<double>(nowMs()) } });
            if (!made.key.isEmpty())
                m_made.insert(made.key, made.entry);
        } else {
            // Not reached, or not readable: once more tomorrow, not every hour.
            m_marks.insert(id, QJsonObject{ { str("mark"), QString() }, { str("at"), static_cast<double>(nowMs()) } });
        }
        QTimer::singleShot(2000, this, &PackShelf::next);
    });
}

void PackShelf::finishRound()
{
    m_inRound = false;
    m_todo.clear();
    if (Service::get()->id() != m_account || !Service::get()->signedIn())
        return;
    QJsonObject plan = noteOf("packs:auto");
    QJsonObject marks = plan.value(str("marks")).toObject();
    QJsonArray lately = plan.value(str("lately")).toArray();
    for (auto it = m_marks.begin(); it != m_marks.end(); ++it) {
        marks.insert(it.key(), it.value());
        lately.append(static_cast<double>(nowMs()));
    }
    while (lately.size() > 20)
        lately.removeFirst();
    for (const QString& id : marks.keys()) {
        if (!instanceOf(id))
            marks.remove(id);
    }
    plan.insert(str("marks"), marks);
    plan.insert(str("lately"), lately);
    setNoteOf("packs:auto", plan);
    if (!m_made.isEmpty())
        setNoteOf("packs:full", {});
    // All of a round in one go: one save of the document, not one for each instance.
    store(m_made);
    m_made = {};
    m_marks = {};
}

// Lists of instances that have been gone from here for a month, and more of them than are kept.
void PackShelf::tidy()
{
    const qint64 now = nowMs();
    QJsonObject mine = here();
    QJsonObject gone = noteOf("packs:gone");
    const QJsonObject before = gone;
    for (auto it = mine.begin(); it != mine.end(); ++it) {
        if (instanceOf(it.value().toString()))
            gone.remove(it.key());
        // An instance folder on a drive that is not there takes all of them away at once; then nothing was deleted.
        else if (!gone.contains(it.key()) && APPLICATION->instances()->count() > 0)
            gone.insert(it.key(), static_cast<double>(now));
    }
    const QStringList drop = SavedPacks::toDrop(all(), mine, gone, now);
    QJsonObject off;
    for (const QString& key : drop) {
        off.insert(key, QJsonObject{ { str("gone"), true }, { str("at"), static_cast<double>(now) } });
        gone.remove(key);
        // Forgotten here as well, so that the instance is saved again when it is played again.
        mine.remove(key);
    }
    if (gone != before)
        setNoteOf("packs:gone", gone);
    if (!drop.isEmpty()) {
        setNoteOf("packs:here", mine);
        store(off);
    }
}

}  // namespace Portal
