// SPDX-License-Identifier: GPL-3.0-only
#include "OptionsFollow.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QSysInfo>
#include <QtConcurrent>

#include "Application.h"
#include "InstanceList.h"
#include "PrivateServers.h"
#include "TogetherBackend.h"
#include "minecraft/sync/SyncAccount.h"
#include "portalaccount/AccountSync.h"
#include "portalaccount/Service.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

using PortalAccount::Service;

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

// Beside the notes of the accounts: which of them this PC's settings go with.
const char* const kPc = "this-pc";
const char* const kOwner = "options:owner";

QList<Sync::Facts> allFacts()
{
    QList<Sync::Facts> out;
    if (!APPLICATION->instances())
        return out;
    for (int i = 0; i < APPLICATION->instances()->count(); ++i) {
        const Sync::Facts facts = Sync::factsOf(APPLICATION->instances()->at(i));
        if (!facts.id.isEmpty())
            out.append(facts);
    }
    return out;
}

double nowMs()
{
    return static_cast<double>(QDateTime::currentMSecsSinceEpoch());
}

}  // namespace

OptionsFollow* OptionsFollow::get()
{
    static OptionsFollow* one = new OptionsFollow(Service::get());
    return one;
}

void OptionsFollow::start()
{
    if (Service::available())
        get();
}

OptionsFollow::~OptionsFollow()
{
    m_watcher.waitForFinished();
}

OptionsFollow::OptionsFollow(QObject* parent) : QObject(parent), m_sync(Sync::Service::instance())
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(1500);
    connect(&m_soon, &QTimer::timeout, this, &OptionsFollow::look);
    connect(&m_watcher, &QFutureWatcher<Sync::Review>::finished, this, &OptionsFollow::lookedAt);
    if (!Service::available())
        return;

    Service* service = Service::get();
    connect(service, &Service::stateChanged, this, [this] {
        if (!Service::get()->signedIn())
            m_emptyFor.clear();
        m_soon.start();
        emptyServers();
        keepServers();
        emit changed();
    });
    connect(service, &Service::lineChanged, this, &OptionsFollow::changed);
    connect(service, &Service::settledChanged, this, [this] { m_soon.start(); });
    connect(m_sync, &Sync::Service::sharedChanged, this, [this] {
        noteServers();
        Together::kept(str("options"));
        Together::kept(str("servers"));
        m_soon.start();
    });
    connect(m_sync, &Sync::Service::optionsChanged, this, [this] {
        keepServers();
        m_soon.start();
    });
    connect(m_sync, &Sync::Service::activity, this, [this] { m_soon.start(); });
    connect(m_sync, &Sync::Service::offerTaken, this, &OptionsFollow::join);
    // Off means that this PC goes its own way; switched on again it is asked anew.
    if (const auto keep = APPLICATION->settings()->getSetting("PortalKeepSettings")) {
        connect(keep.get(), &Setting::SettingChanged, this, [this](const Setting&, const QVariant& on) {
            if (!on.toBool())
                leave();
            m_soon.start();
        });
    }
    // A server made private leaves the account's list as well, not only when a game is played next.
    connect(&PrivateServers::Store::get(), &PrivateServers::Store::changed, this, [this] {
        if (servers()) {
            m_sync->followServers(false);
            m_sync->followServers(true);
        }
    });

    PortalAccount::AccountSync::Source source;
    source.key = str("options");
    source.read = [this] { return read(); };
    source.apply = [this](const QJsonObject& changed) { apply(changed); };
    source.before = [this](const QJsonObject& there) { m_emptyFor = there.isEmpty() ? account() : QString(); };
    source.heard = [this] { m_soon.start(); };
    source.sent = [this](bool sent) {
        // The first PC: its settings are the account's now.
        if (sent && !joined() && emptyThere())
            join();
        m_soon.start();
    };
    Together::keep(source);
    keepServers();
    m_soon.start();
}

// ---- whose settings these are -----------------------------------------------

QString OptionsFollow::account() const
{
    return Service::get()->id();
}

QJsonObject OptionsFollow::note(const QString& name) const
{
    return Service::get()->box().note(account(), name).toObject();
}

void OptionsFollow::setNote(const QString& name, const QJsonObject& value)
{
    if (!account().isEmpty())
        Service::get()->box().setNote(account(), name, value.isEmpty() ? QJsonValue() : QJsonValue(value));
}

bool OptionsFollow::joined() const
{
    return !account().isEmpty() && Service::get()->box().note(str(kPc), str(kOwner)).toString() == account();
}

bool OptionsFollow::ownedByOther() const
{
    const QString owner = Service::get()->box().note(str(kPc), str(kOwner)).toString();
    // One that is not on this PC any more has left its place.
    return !owner.isEmpty() && owner != account() && Service::get()->box().accounts().contains(owner);
}

void OptionsFollow::join()
{
    if (account().isEmpty())
        return;
    if (joined())
        return;
    m_emptyFor.clear();
    Service::get()->box().setNote(str(kPc), str(kOwner), account());
    // Where the two still differ, that is how this PC was found and not a change to send.
    Together::asFound(str("options"));
    m_soon.start();
    emit changed();
}

void OptionsFollow::leave()
{
    if (!Service::get()->box().note(str(kPc), str(kOwner)).toString().isEmpty())
        Service::get()->box().setNote(str(kPc), str(kOwner), QJsonValue());
}

void OptionsFollow::useThisAccount()
{
    leave();
    look();
}

QJsonObject OptionsFollow::there() const
{
    return note(str("sync:options")).value(str("values")).toObject();
}

bool OptionsFollow::emptyThere() const
{
    const Service* service = Service::get();
    if (!service->signedIn())
        return false;
    if (m_emptyFor == account())
        return true;
    return there().isEmpty() && service->settled() && service->revsKnown() && service->revs().value(str("options")).toInt() == 0;
}

bool OptionsFollow::offline() const
{
    return !Service::available() || !Service::get()->signedIn();
}

// ---- there and back ---------------------------------------------------------

QJsonObject OptionsFollow::read() const
{
    const Sync::Options options = m_sync->options();
    const bool on = options.enabled && options.firstSource.isEmpty();
    // Until this PC follows, what it has is its own: the account's own copy is said back to it, so nothing counts as a
    // change. Only an account with nothing yet starts from here.
    if (!on || (!joined() && (ownedByOther() || !emptyThere())))
        return there();
    QJsonObject out = Sync::OnAccount::fields(m_sync->travelling(), options.categories);
    // What came in and is not in the shared file yet, because Portal was closed too soon, is not a change back.
    const QJsonObject coming = note(str("options:coming"));
    for (auto it = coming.begin(); it != coming.end(); ++it) {
        const QJsonObject one = it.value().toObject();
        if (out.value(it.key()) == one.value(str("had")))
            out.insert(it.key(), one.value(str("gets")));
    }
    return out;
}

void OptionsFollow::apply(const QJsonObject& changed)
{
    m_soon.start();
    const Sync::Options options = m_sync->options();
    // Refused here, it stays what the account has and is offered.
    if (!joined() || !options.enabled || !options.firstSource.isEmpty() || options.rule != QLatin1String("lastPlayed"))
        return;
    takeIn(changed.keys());
}

QList<Sync::SharedValue> OptionsFollow::valuesThere(const QStringList& names) const
{
    const QJsonObject kept = note(str("sync:options"));
    return Sync::OnAccount::values(kept.value(str("values")).toObject(), kept.value(str("at")).toObject(), names, tr("your other PC"), QDateTime::currentDateTimeUtc());
}

void OptionsFollow::takeIn(const QStringList& names)
{
    const QList<Sync::SharedValue> values = valuesThere(names);
    if (values.isEmpty())
        return;
    const QJsonObject here = Sync::OnAccount::fields(m_sync->travelling());
    const QJsonObject gets = Sync::OnAccount::fields(values);
    QJsonObject coming = note(str("options:coming"));
    for (auto it = gets.begin(); it != gets.end(); ++it)
        coming.insert(it.key(), QJsonObject{ { str("had"), here.value(it.key()) }, { str("gets"), it.value() } });
    setNote(str("options:coming"), coming);
    m_sync->takeIn(values);
}

void OptionsFollow::setState(const QString& state)
{
    if (state != QLatin1String("offer") && state != QLatin1String("elsewhere"))
        m_changes = m_instances = 0;
    m_state = state;
    emit changed();
}

// Where things stand, asked after anything that may have changed it.
void OptionsFollow::look()
{
    m_soon.stop();
    if (!Service::available() || account().isEmpty() || !APPLICATION->settings()->get("PortalKeepSettings").toBool()) {
        setState(str("none"));
        return;
    }
    const Sync::Options options = m_sync->options();
    if (!options.enabled)
        leave();

    // Only what this build knows and could write counts, or a newer Portal's fields would be offered for ever.
    const QJsonObject theirs = Sync::OnAccount::fields(valuesThere(there().keys()));

    if (options.firstSource == Sync::AccountSource) {
        // Picked and not looked through yet. After a start the sync service has to be told again what it was.
        const bool alone = note(str("options:chosen")).value(str("alone")).toBool();
        const QJsonObject here = Sync::OnAccount::fields(m_sync->travelling());
        m_sync->setOffer(valuesThere(alone ? theirs.keys() : Sync::OnAccount::differing(here, theirs, note(str("options:declined")))), alone);
        setState(str("chosen"));
        return;
    }
    if (!Service::get()->signedIn()) {
        // Nothing is offered that may be an old story by now.
        setState(joined() ? str("same") : theirs.isEmpty() ? str("none") : str("waiting"));
        return;
    }
    if (ownedByOther()) {
        setState(options.enabled ? str("other") : str("none"));
        return;
    }
    if (!options.enabled) {
        if (theirs.isEmpty())
            setState(str("waiting"));
        else
            lookAt(theirs.keys(), true);
        return;
    }
    if (!options.firstSource.isEmpty()) {
        setState(str("waiting"));
        return;
    }

    QJsonObject coming = note(str("options:coming"));
    if (!coming.isEmpty()) {
        if (m_sync->takingIn())
            return;  // its end is an activity, and that brings us back here
        const QJsonObject here = Sync::OnAccount::fields(m_sync->travelling());
        QStringList again;
        for (auto it = coming.begin(); it != coming.end(); ++it) {
            const QJsonObject one = it.value().toObject();
            if (here.value(it.key()) == one.value(str("had")) && theirs.value(it.key()) == one.value(str("gets")) && one.value(str("had")) != one.value(str("gets")))
                again.append(it.key());
        }
        setNote(str("options:coming"), {});
        if (!again.isEmpty() && options.rule == QLatin1String("lastPlayed"))
            takeIn(again);
    }

    if (theirs.isEmpty()) {
        // Nothing with the account yet: this PC's go there, and it follows from then on (see `sent`).
        if (emptyThere()) {
            m_emptyFor = account();
            Together::kept(str("options"));
        }
        setState(str("waiting"));
        return;
    }
    if (options.rule != QLatin1String("lastPlayed")) {
        join();
        setState(str("source"));
        return;
    }
    const QJsonObject here = Sync::OnAccount::fields(m_sync->travelling());
    const QStringList names = Sync::OnAccount::differing(here, theirs, note(str("options:declined")));
    if (names.isEmpty()) {
        join();
        setState(str("same"));
        return;
    }
    lookAt(names, false);
}

// How many settings of how many instances the account's values would change: worked out on a copy, by a worker.
void OptionsFollow::lookAt(const QStringList& names, bool alone)
{
    const QString waiting = alone ? str("elsewhere") : str("offer");
    const QList<Sync::Facts> facts = allFacts();
    QByteArray question = alone ? "alone" : "on";
    const QJsonObject theirs = there();
    for (const QString& name : names)
        question += '\n' + name.toUtf8() + '=' + theirs.value(name).toString().toUtf8();
    const Sync::Options options = m_sync->options();
    question += '\n' + QByteArray::number(options.categories.toInt()) + options.scope.toUtf8() + options.chosen.join(QLatin1Char(',')).toUtf8();
    for (const Sync::Facts& one : facts)
        question += '\n' + one.id.toUtf8();
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(question, QCryptographicHash::Sha1).toHex());
    if (hash == m_answered) {
        setState(waiting);
        return;
    }
    // Nothing is asked and nothing looked at while somebody plays.
    if (std::any_of(facts.cbegin(), facts.cend(), [](const Sync::Facts& one) { return one.busy; }))
        return;
    if (m_watcher.isRunning())
        return;
    m_asked = hash;
    m_askedNames = names;
    m_sync->setOffer(valuesThere(names), alone);
    if (m_state != waiting)
        setState(str("looking"));
    Sync::Service* sync = m_sync;
    m_watcher.setFuture(QtConcurrent::run([sync, facts] { return sync->lookAtOffer(facts); }));
}

void OptionsFollow::lookedAt()
{
    const Sync::Review review = m_watcher.result();
    const Sync::Options options = m_sync->options();
    if (review.stopped) {
        QTimer::singleShot(30 * 1000, this, &OptionsFollow::look);
        return;
    }
    int changes = 0;
    for (const Sync::ReviewGroup& group : review.groups)
        changes += static_cast<int>(group.changes.size());
    if (options.enabled && options.firstSource.isEmpty() && changes == 0 && review.problems.isEmpty()) {
        // Nothing on this PC would look different, so there is nothing to ask: a key for a mod that is not here yet, say.
        const QStringList names = m_askedNames;
        join();
        takeIn(names);
        m_soon.start();
        return;
    }
    m_answered = m_asked;
    m_changes = changes;
    m_instances = static_cast<int>(review.groups.size());
    look();
}

bool OptionsFollow::prepare()
{
    const Sync::Options options = m_sync->options();
    const QJsonObject theirs = Sync::OnAccount::fields(valuesThere(there().keys()));
    const QJsonObject here = Sync::OnAccount::fields(m_sync->travelling());
    const QStringList names = options.enabled ? Sync::OnAccount::differing(here, theirs, note(str("options:declined"))) : theirs.keys();
    if (names.isEmpty())
        return false;
    setNote(str("options:chosen"), { { str("alone"), !options.enabled } });
    m_sync->setOffer(valuesThere(names), !options.enabled);
    if (ownedByOther())
        leave();
    return true;
}

void OptionsFollow::keepMine()
{
    const QJsonObject theirs = Sync::OnAccount::fields(valuesThere(there().keys()));
    const QJsonObject here = Sync::OnAccount::fields(m_sync->travelling());
    QJsonObject declined;
    for (const QString& name : Sync::OnAccount::differing(here, theirs, {}))
        declined.insert(name, theirs.value(name));
    setNote(str("options:declined"), declined);
    Sync::Options options = m_sync->options();
    if (options.firstSource == Sync::AccountSource) {
        // Picked, then thought better of: back to how it was.
        if (m_sync->offerAlone())
            options.enabled = false;
        options.firstSource.clear();
        m_sync->setOptions(options);
    }
    if (options.enabled && Service::get()->signedIn())
        join();
    else if (!options.enabled)
        setNote(str("options:aside"), { { str("at"), nowMs() } });
    look();
}

bool OptionsFollow::aside() const
{
    return Service::available() && !note(str("options:aside")).isEmpty();
}

void OptionsFollow::putAside()
{
    setNote(str("options:aside"), { { str("at"), nowMs() } });
    emit changed();
}

// ---- the server list --------------------------------------------------------

bool OptionsFollow::servers() const
{
    return Service::available() && !note(str("servers:on")).isEmpty();
}

void OptionsFollow::setServers(bool on)
{
    if (!Service::available() || account().isEmpty() || on == servers())
        return;
    setNote(str("servers:on"), on ? QJsonObject{ { str("at"), nowMs() } } : QJsonObject());
    if (on) {
        setNote(str("servers:empty"), {});
        // Without its own switch there would be no shared list to keep.
        Sync::Options options = m_sync->options();
        if (!options.categories.testFlag(Sync::Category::ServerList)) {
            options.categories.setFlag(Sync::Category::ServerList, true);
            m_sync->setOptions(options);
        }
        keepServers();
    } else {
        // Off means gone from the account too, on every PC.
        setNote(str("servers:empty"), { { str("at"), nowMs() } });
        setNote(str("servers:seen"), {});
        m_serversKept = false;
        m_sync->followServers(false);
        emptyServers();
    }
    emit changed();
}

void OptionsFollow::keepServers()
{
    const Sync::Options options = m_sync->options();
    const bool wanted = servers() && options.enabled && options.categories.testFlag(Sync::Category::ServerList);
    m_sync->followServers(wanted);
    if (!wanted || m_serversKept || !Service::get()->signedIn() || !note(str("servers:empty")).isEmpty()) {
        m_serversKept = m_serversKept && wanted && Service::get()->signedIn();
        return;
    }
    m_serversKept = true;
    PortalAccount::AccountSync::Source source;
    source.key = str("servers");
    source.ready = [this] {
        const Sync::Options now = m_sync->options();
        return servers() && now.enabled && now.firstSource.isEmpty() && now.categories.testFlag(Sync::Category::ServerList);
    };
    source.read = [this] { return readServers(); };
    source.apply = [this](const QJsonObject& changed) { m_sync->takeServers(Sync::OnAccount::serversToAdd(changed), tr("your other PC")); };
    source.cleared = [this](double at) {
        if (at <= note(str("servers:on")).value(str("at")).toDouble())
            return;
        // Switched off on another PC, which took the list off the account. It is not filled again from here.
        setNote(str("servers:on"), {});
        setNote(str("servers:seen"), {});
        m_serversKept = false;
        m_sync->followServers(false);
        emit changed();
    };
    Together::keep(source);
}

QJsonObject OptionsFollow::readServers() const
{
    const auto servers = m_sync->sharedServers();
    if (!servers || !this->servers())
        return {};
    QSet<QString> seen;
    for (const QJsonValue& one : note(str("servers:seen")).value(str("list")).toArray())
        seen.insert(one.toString());
    return Sync::OnAccount::serverFields(*servers, seen);
}

void OptionsFollow::noteServers()
{
    const auto servers = m_sync->sharedServers();
    if (!servers || !this->servers())
        return;
    QJsonArray list = note(str("servers:seen")).value(str("list")).toArray();
    const qsizetype before = list.size();
    for (const ServersDat::Entry& one : *servers) {
        const QString field = Sync::OnAccount::serverField(one.address);
        if (!field.isEmpty() && !list.contains(field))
            list.append(field);
    }
    while (list.size() > 3 * Sync::OnAccount::kMostServers)
        list.removeFirst();
    if (list.size() != before)
        setNote(str("servers:seen"), { { str("list"), list } });
}

// The list is taken off the account: an empty document that says when. Without a connection it waits for the next sign-in.
void OptionsFollow::emptyServers()
{
    Service* service = Service::get();
    const QString account = this->account();
    const double when = note(str("servers:empty")).value(str("at")).toDouble();
    if (when <= 0 || !service->signedIn() || m_emptying)
        return;
    m_emptying = true;
    service->call(this, "GET", str("/sync/servers"), {}, [this, service, account, when](const PortalAccount::Reply& got) {
        m_emptying = false;
        if (account != service->id() || note(str("servers:empty")).value(str("at")).toDouble() != when)
            return;
        const auto done = [this] {
            setNote(str("servers:empty"), {});
            setNote(str("sync:servers"), {});
        };
        if (got.status == 404) {
            done();
            return;
        }
        if (!got.ok)
            return;
        m_emptying = true;
        const QJsonObject body{ { str("rev"), got.body.value(str("rev")) },
                                { str("device"), QSysInfo::prettyProductName().left(40) },
                                { str("body"), QJsonObject{ { str("values"), QJsonObject() }, { str("at"), QJsonObject() }, { str("cleared"), when } } } };
        service->call(this, "PUT", str("/sync/servers"), body, [this, service, account, when, done](const PortalAccount::Reply& put) {
            m_emptying = false;
            if (account != service->id() || note(str("servers:empty")).value(str("at")).toDouble() != when)
                return;
            if (put.ok)
                done();
            else if (put.status == 409)
                QTimer::singleShot(5000, this, &OptionsFollow::emptyServers);
        });
    });
}

}  // namespace Portal
