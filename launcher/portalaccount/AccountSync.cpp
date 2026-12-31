// SPDX-License-Identifier: GPL-3.0-only
#include "AccountSync.h"

#include <QDateTime>
#include <QSysInfo>

#include <algorithm>

#include "Account.h"
#include "AccountStore.h"

namespace PortalAccount {

namespace {

// Notes that are about this PC rather than about one account are kept under this name.
QString thisPc()
{
    return QStringLiteral("this-pc");
}

constexpr qint64 kUnknownFor = 24LL * 60 * 60 * 1000;

}  // namespace

Kept Kept::read(const QJsonObject& body)
{
    Kept kept;
    kept.values = body.value(QStringLiteral("values")).toObject();
    kept.at = body.value(QStringLiteral("at")).toObject();
    kept.cleared = std::max(0.0, body.value(QStringLiteral("cleared")).toDouble());
    return kept;
}

QJsonObject Kept::json() const
{
    QJsonObject out{ { QStringLiteral("values"), values }, { QStringLiteral("at"), at } };
    if (cleared > 0)
        out.insert(QStringLiteral("cleared"), cleared);
    return out;
}

Merged mergeKept(const Kept& here, const Kept& there, const KeepBoth& join)
{
    Merged merged;
    merged.result = there;
    merged.result.cleared = std::max(here.cleared, there.cleared);
    for (auto it = here.values.begin(); it != here.values.end(); ++it) {
        const QString field = it.key();
        const double mine = here.at.value(field).toDouble();
        if (join && there.values.contains(field)) {
            const QJsonValue has = there.values.value(field);
            const QJsonValue both = it.value() == has ? has : join(it.value(), has);
            merged.result.values.insert(field, both);
            merged.result.at.insert(field, std::max(mine, there.at.value(field).toDouble()));
            merged.sendThere |= both != has;
            continue;
        }
        if (!there.values.contains(field) || mine > there.at.value(field).toDouble()) {
            merged.result.values.insert(field, it.value());
            merged.result.at.insert(field, mine);
            merged.sendThere = true;
        }
    }
    for (auto it = merged.result.values.begin(); it != merged.result.values.end(); ++it) {
        if (!here.values.contains(it.key()) || here.values.value(it.key()) != it.value())
            merged.takeHere.append(it.key());
    }
    return merged;
}

bool noteChanges(Kept& here, const QJsonObject& now, double time, bool chosen)
{
    bool changed = false;
    for (auto it = now.begin(); it != now.end(); ++it) {
        const bool known = here.values.contains(it.key());
        if (known && here.values.value(it.key()) == it.value())
            continue;
        here.at.insert(it.key(), known ? std::max(time, here.at.value(it.key()).toDouble() + 1.0) : chosen ? time : 0.0);
        here.values.insert(it.key(), it.value());
        changed = true;
    }
    return changed;
}

AccountSync::AccountSync(Account* account, QObject* parent) : QObject(parent), m_service(account)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(4000);
    connect(&m_soon, &QTimer::timeout, this, [this] {
        const QStringList keys = m_waiting;
        m_waiting.clear();
        for (const QString& key : keys)
            push(key);
    });
    connect(m_service, &Account::stateChanged, this, &AccountSync::start);
    connect(m_service, &Account::settledChanged, this, &AccountSync::settle);
}

void AccountSync::setPace(int sendAfterMs, int againAfterMs)
{
    m_soon.setInterval(sendAfterMs);
    m_againAfter = againAfterMs;
}

void AccountSync::add(const Source& source)
{
    State state;
    state.source = source;
    m_states.insert(source.key, state);
    if (m_service->signedIn() && wanted(m_states[source.key])) {
        m_account = m_service->id();
        load(m_states[source.key]);
        if (m_service->settled())
            settleOne(source.key);
        else
            pull(source.key);
    }
}

bool AccountSync::wanted(const State& state) const
{
    return (m_enabled || state.source.always) && (!state.source.ready || state.source.ready());
}

void AccountSync::back(const QString& key)
{
    const auto found = m_states.find(key);
    if (found == m_states.end() || !m_service->signedIn() || !wanted(found.value()))
        return;
    m_account = m_service->id();
    load(found.value());
    pull(key);
}

void AccountSync::setEnabled(bool enabled, bool fromAccount)
{
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    // What is always kept goes on; the rest stops here, or starts again from the account's copy.
    m_waiting.removeIf([this](const QString& key) { return !wanted(m_states[key]); });
    for (auto it = m_states.begin(); it != m_states.end(); ++it)
        it->fromAccount = enabled && fromAccount && !it->source.always;
    m_account.clear();
    start();
}

void AccountSync::start()
{
    if (!m_service->signedIn()) {
        m_account.clear();
        m_waiting.clear();
        return;
    }
    if (m_account == m_service->id())
        return;
    // Another account, or the first sign-in of this run: what was noted belongs to the account.
    m_account = m_service->id();
    m_waiting.clear();
    for (auto it = m_states.begin(); it != m_states.end(); ++it) {
        if (wanted(it.value()))
            load(it.value());
    }
    if (m_service->settled())
        settle();
}

// The service has said where each kept document stands (or cannot say). One that stands where this PC last
// read it is not fetched again: what is here is what is there, plus whatever changed here since.
void AccountSync::settle()
{
    if (m_account.isEmpty() || m_account != m_service->id())
        return;
    for (const QString& key : m_states.keys())
        settleOne(key);
}

void AccountSync::settleOne(const QString& key)
{
    State& state = m_states[key];
    if (!wanted(state) || state.busy || quiet(state))
        return;
    if (!m_service->revsKnown() || m_service->revs().value(key).toInt() != state.rev) {
        pull(key);
        return;
    }
    state.known = true;
    // Also when it was known before: what could not be sent while the line was down goes now.
    if (state.unsent && !m_waiting.contains(key)) {
        m_waiting.append(key);
        m_soon.start();
    }
}

void AccountSync::load(State& state)
{
    const QJsonObject note = m_service->box().note(m_account, QStringLiteral("sync:") + state.source.key).toObject();
    state.rev = note.value(QStringLiteral("rev")).toInt();
    state.unsent = note.value(QStringLiteral("unsent")).toBool();
    state.here = Kept::read(note);
    state.held = note.value(QStringLiteral("held")).toObject();
    state.quietUntil = static_cast<qint64>(note.value(QStringLiteral("quiet")).toDouble());
    state.known = false;
    state.busy = false;
    state.again = false;
    state.tries = 0;
    state.resting = false;
    state.misses = 0;

    if (state.source.ofThisPc) {
        // Whose choices this PC's values are right now. Another account's: they are not changes this one made.
        // What this account had here last time is put back, so its own copy is what is compared and sent, and
        // somebody sharing the PC never finds a sibling's theme, language or privacy choices in their account.
        const QString ownerNote = QStringLiteral("owner:") + state.source.key;
        const QString owner = m_service->box().note(thisPc(), ownerNote).toString();
        if (!owner.isEmpty() && owner != m_account && !state.here.values.isEmpty()) {
            const QJsonObject pc = state.source.read();
            QJsonObject own;
            for (auto it = state.here.values.begin(); it != state.here.values.end(); ++it) {
                // where this PC did not follow the account, what it had instead
                const QJsonValue had = state.held.contains(it.key()) ? state.held.value(it.key()) : it.value();
                if (pc.contains(it.key()) && pc.value(it.key()) != had)
                    own.insert(it.key(), had);
            }
            if (!own.isEmpty())
                applyHere(state, own);
        }
        if (owner != m_account)
            m_service->box().setNote(thisPc(), ownerNote, m_account);
    }
    if (state.fromAccount) {
        // Switched on again: what is different here is how it was found, not a change to send. The account's copy
        // is read whether or not it moved, and wins wherever it has a value.
        state.fromAccount = false;
        state.held = {};
        const QJsonObject pc = state.source.read();
        for (auto it = pc.begin(); it != pc.end(); ++it) {
            if (state.here.values.value(it.key()) != it.value() || !state.here.values.contains(it.key())) {
                state.here.values.insert(it.key(), it.value());
                state.here.at.insert(it.key(), 0.0);
            }
        }
        state.rev = -1;
        state.unsent = false;
        save(state);
        return;
    }
    // How things stand before the account's copy is read: a change made while that is on its way is then a change.
    if (!quiet(state) && look(state)) {
        state.unsent = true;
        save(state);
    }
}

void AccountSync::save(const State& state)
{
    QJsonObject note = state.here.json();
    note.insert(QStringLiteral("rev"), state.rev);
    // Something here has not reached the account yet; kept, so a start that reads nothing still sends it.
    if (state.unsent)
        note.insert(QStringLiteral("unsent"), true);
    if (!state.held.isEmpty())
        note.insert(QStringLiteral("held"), state.held);
    if (quiet(state))
        note.insert(QStringLiteral("quiet"), static_cast<double>(state.quietUntil));
    m_service->box().setNote(m_account, QStringLiteral("sync:") + state.source.key, note);
}

bool AccountSync::quiet(const State& state)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    // One far ahead was written by a clock that was wrong.
    return state.quietUntil > now && state.quietUntil <= now + kUnknownFor;
}

bool AccountSync::unknownThere(State& state, const Reply& reply)
{
    if (reply.status != 404 || reply.error != QLatin1String("no_document"))
        return false;
    state.here = {};
    state.held = {};
    state.rev = 0;
    state.unsent = false;
    state.again = false;
    state.quietUntil = QDateTime::currentMSecsSinceEpoch() + kUnknownFor;
    save(state);
    return true;
}

bool AccountSync::look(State& state)
{
    QJsonObject now = state.source.read();
    for (const QString& field : state.held.keys()) {
        if (!now.contains(field))
            continue;
        if (now.value(field) == state.held.value(field))
            now.insert(field, state.here.values.value(field));
        else
            state.held.remove(field);  // somebody chose something here since
    }
    return noteChanges(state.here, now, static_cast<double>(QDateTime::currentMSecsSinceEpoch()), state.source.chosen);
}

void AccountSync::touched(const QString& key)
{
    const auto found = m_states.find(key);
    // While values from the account are being put in place, the source reports each of them: none is a change made here.
    if (m_applying || found == m_states.end() || !wanted(found.value()) || !m_service->signedIn() || m_account != m_service->id() || quiet(found.value()))
        return;
    if (!look(found.value()))
        return;
    found.value().unsent = true;
    save(found.value());
    if (!m_waiting.contains(key))
        m_waiting.append(key);
    m_soon.start();
}

void AccountSync::applyHere(State& state, const QJsonObject& changed)
{
    const bool before = m_applying;
    m_applying = true;
    state.source.apply(changed);
    m_applying = before;
    // A source may round or refuse a value. The account keeps what was chosen elsewhere, and this PC what it has.
    holdWhatDiffers(state);
}

void AccountSync::asFound(const QString& key)
{
    const auto found = m_states.find(key);
    if (found == m_states.end() || !wanted(found.value()) || !m_service->signedIn() || m_account != m_service->id() || quiet(found.value()))
        return;
    holdWhatDiffers(found.value());
    save(found.value());
    touched(key);  // what only this PC has is still to go
}

void AccountSync::holdWhatDiffers(State& state)
{
    const QJsonObject now = state.source.read();
    for (auto it = now.begin(); it != now.end(); ++it) {
        if (!state.here.values.contains(it.key()) || state.here.values.value(it.key()) == it.value())
            state.held.remove(it.key());
        else
            state.held.insert(it.key(), it.value());
    }
}

void AccountSync::take(State& state, int rev, const Kept& there)
{
    if (there.cleared > state.here.cleared) {
        // Emptied by the account since: nothing noted here is a change to send any more.
        state.here = {};
        state.here.cleared = there.cleared;
        if (state.source.cleared)
            state.source.cleared(there.cleared);
    }
    if (state.source.before)
        state.source.before(there.values);
    look(state);
    const Merged merged = mergeKept(state.here, there, state.source.join);
    QJsonObject changed;
    for (const QString& field : merged.takeHere)
        changed.insert(field, merged.result.values.value(field));
    state.here = merged.result;
    state.rev = rev;
    state.known = true;
    state.unsent = merged.sendThere;
    save(state);
    if (!changed.isEmpty()) {
        applyHere(state, changed);
        save(state);
        emit applied(state.source.key, static_cast<int>(changed.size()));
    }
    if (merged.sendThere && !m_waiting.contains(state.source.key)) {
        m_waiting.append(state.source.key);
        m_soon.start();
    } else if (!merged.sendThere) {
        said(state, false);
    }
    if (state.source.heard)
        state.source.heard();
}

void AccountSync::said(State& state, bool changed)
{
    if (state.source.sent)
        state.source.sent(changed);
    emit sent(state.source.key, changed);
}

void AccountSync::pull(const QString& key)
{
    State& state = m_states[key];
    if (state.busy || quiet(state))
        return;
    state.busy = true;
    const QString account = m_account;
    m_service->call(this, "GET", QStringLiteral("/sync/") + key, {}, [this, key, account](const Reply& reply) {
        const auto at = m_states.find(key);
        if (at == m_states.end() || account != m_account)
            return;
        State& now = at.value();
        now.busy = false;
        // Switched off, or nothing to apply it to, while the answer was on its way.
        if (!wanted(now))
            return;
        if (reply.ok || reply.status == 404)
            now.misses = 0;
        if (unknownThere(now, reply))
            return;
        if (reply.ok)
            take(now, reply.body.value(QStringLiteral("rev")).toInt(), Kept::read(reply.body.value(QStringLiteral("body")).toObject()));
        else if (reply.status == 404)
            take(now, 0, {});
        else {
            // Not reached. What the account has is not known until it is read, so nothing is sent over it either.
            now.known = false;
            tryAgain(key, reply);
        }
    });
}

bool AccountSync::tryAgain(const QString& key, const Reply& reply)
{
    if (reply.status != 0 && reply.status != 429 && reply.status < 500)
        return false;
    State& state = m_states[key];
    if (state.resting)
        return true;
    state.resting = true;
    // Longer each time, up to sixteen times as long: a PC may be without a connection for hours.
    const int rest = m_againAfter * (1 << std::min(state.misses, 4));
    ++state.misses;
    QTimer::singleShot(std::max(rest, reply.retryAfter * 1000), this, [this, key, account = m_account] {
        const auto found = m_states.find(key);
        if (found == m_states.end() || account != m_account)
            return;
        found->resting = false;
        if (!found->busy && (found->unsent || !found->known))
            push(key);
    });
    return true;
}

void AccountSync::push(const QString& key)
{
    const auto found = m_states.find(key);
    if (found == m_states.end() || !wanted(found.value()) || !m_service->signedIn() || m_account != m_service->id())
        return;
    State& state = found.value();
    if (quiet(state))
        return;
    if (!state.known) {
        // Never send over a copy that has not been read: it could undo another PC's changes.
        pull(key);
        return;
    }
    if (state.busy) {
        state.again = true;
        return;
    }
    state.busy = true;
    const QString account = m_account;
    const QJsonObject body{ { QStringLiteral("rev"), state.rev },
                            { QStringLiteral("device"), QSysInfo::prettyProductName().left(40) },
                            { QStringLiteral("body"), state.here.json() } };
    m_service->call(this, "PUT", QStringLiteral("/sync/") + key, body, [this, key, account](const Reply& reply) {
        const auto at = m_states.find(key);
        if (at == m_states.end() || account != m_account)
            return;
        State& now = at.value();
        now.busy = false;
        if (reply.ok) {
            now.rev = reply.body.value(QStringLiteral("rev")).toInt();
            now.tries = 0;
            now.misses = 0;
            // Changed while this was on its way: that is still to go, whatever happens to Portal before it does.
            now.unsent = now.again || m_waiting.contains(key);
            save(now);
            if (!now.unsent)
                said(now, true);
        } else if (unknownThere(now, reply)) {
            return;
        } else if (reply.status == 409 && now.tries < 3 && wanted(now)) {
            // Another PC was first. Its copy and this one are put together and sent again.
            ++now.tries;
            const QJsonObject current = reply.body.value(QStringLiteral("current")).toObject();
            take(now, current.value(QStringLiteral("rev")).toInt(), Kept::read(current.value(QStringLiteral("body")).toObject()));
            return;
        } else if (reply.status == 409 && wanted(now)) {
            // Three PCs in a row were first. It rests, then reads the account's copy afresh and sends again:
            // what changed here is still noted as not sent, so it is not lost and not given up on.
            now.tries = 0;
            now.known = false;
            now.again = false;
            QTimer::singleShot(m_againAfter, this, [this, key, account] {
                if (account == m_account)
                    push(key);
            });
            return;
        } else if (reply.status != 409 && tryAgain(key, reply)) {
            // What changed meanwhile goes with it.
            now.again = false;
            return;
        }
        if (now.again) {
            now.again = false;
            push(key);
        }
    });
}

}  // namespace PortalAccount
