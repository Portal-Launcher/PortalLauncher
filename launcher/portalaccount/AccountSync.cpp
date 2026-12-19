// SPDX-License-Identifier: GPL-3.0-only
#include "AccountSync.h"

#include <QDateTime>
#include <QSysInfo>

#include "Service.h"
#include "TokenBox.h"

namespace PortalAccount {

Kept Kept::read(const QJsonObject& body)
{
    Kept kept;
    kept.values = body.value(QStringLiteral("values")).toObject();
    kept.at = body.value(QStringLiteral("at")).toObject();
    return kept;
}

QJsonObject Kept::json() const
{
    return QJsonObject{ { QStringLiteral("values"), values }, { QStringLiteral("at"), at } };
}

Merged mergeKept(const Kept& here, const Kept& there)
{
    Merged merged;
    merged.result = there;
    for (auto it = here.values.begin(); it != here.values.end(); ++it) {
        const QString field = it.key();
        const double mine = here.at.value(field).toDouble();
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

AccountSync::AccountSync(Service* service, QObject* parent) : QObject(parent), m_service(service)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(4000);
    connect(&m_soon, &QTimer::timeout, this, [this] {
        const QStringList keys = m_waiting;
        m_waiting.clear();
        for (const QString& key : keys)
            push(key);
    });
    connect(m_service, &Service::stateChanged, this, &AccountSync::start);
}

void AccountSync::add(const Source& source)
{
    State state;
    state.source = source;
    m_states.insert(source.key, state);
    if (m_service->signedIn() && m_enabled) {
        m_account = m_service->id();
        load(m_states[source.key]);
        pull(source.key);
    }
}

void AccountSync::setEnabled(bool enabled)
{
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    m_waiting.clear();
    m_soon.stop();
    if (enabled) {
        m_account.clear();
        start();
    }
}

void AccountSync::start()
{
    if (!m_enabled || !m_service->signedIn()) {
        if (!m_service->signedIn())
            m_account.clear();
        return;
    }
    if (m_account == m_service->id())
        return;
    // Another account, or the first sign-in of this run: what was noted belongs to the account.
    m_account = m_service->id();
    m_waiting.clear();
    for (auto it = m_states.begin(); it != m_states.end(); ++it) {
        load(it.value());
        pull(it.key());
    }
}

void AccountSync::load(State& state)
{
    const QJsonObject note = m_service->box().note(m_account, QStringLiteral("sync:") + state.source.key).toObject();
    state.rev = note.value(QStringLiteral("rev")).toInt();
    state.here = Kept::read(note);
    state.known = false;
    state.busy = false;
    state.again = false;
    state.tries = 0;
}

void AccountSync::save(const State& state)
{
    QJsonObject note = state.here.json();
    note.insert(QStringLiteral("rev"), state.rev);
    m_service->box().setNote(m_account, QStringLiteral("sync:") + state.source.key, note);
}

bool AccountSync::look(State& state)
{
    const QJsonObject now = state.source.read();
    const double time = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    // The first look on this PC: nothing here counts as a change yet, so what the account has wins.
    const bool first = state.here.values.isEmpty() && state.here.at.isEmpty();
    bool changed = false;
    for (auto it = now.begin(); it != now.end(); ++it) {
        if (state.here.values.contains(it.key()) && state.here.values.value(it.key()) == it.value())
            continue;
        state.here.values.insert(it.key(), it.value());
        state.here.at.insert(it.key(), first ? 0.0 : time);
        changed = true;
    }
    return changed;
}

void AccountSync::touched(const QString& key)
{
    const auto found = m_states.find(key);
    if (found == m_states.end() || !m_enabled || !m_service->signedIn() || m_account != m_service->id())
        return;
    if (!look(found.value()))
        return;
    save(found.value());
    if (!m_waiting.contains(key))
        m_waiting.append(key);
    m_soon.start();
}

void AccountSync::take(State& state, int rev, const Kept& there)
{
    look(state);
    const Merged merged = mergeKept(state.here, there);
    QJsonObject changed;
    for (const QString& field : merged.takeHere)
        changed.insert(field, merged.result.values.value(field));
    state.here = merged.result;
    state.rev = rev;
    state.known = true;
    save(state);
    if (!changed.isEmpty()) {
        state.source.apply(changed);
        // What applying turned into is what is here now; a source may round or refuse a value.
        const QJsonObject now = state.source.read();
        for (auto it = now.begin(); it != now.end(); ++it)
            state.here.values.insert(it.key(), it.value());
        save(state);
        emit applied(state.source.key, static_cast<int>(changed.size()));
    }
    if (merged.sendThere && !m_waiting.contains(state.source.key)) {
        m_waiting.append(state.source.key);
        m_soon.start();
    }
}

void AccountSync::pull(const QString& key)
{
    State& state = m_states[key];
    if (state.busy)
        return;
    state.busy = true;
    const QString account = m_account;
    m_service->call(this, "GET", QStringLiteral("/sync/") + key, {}, [this, key, account](const Reply& reply) {
        const auto at = m_states.find(key);
        if (at == m_states.end() || account != m_account)
            return;
        State& now = at.value();
        now.busy = false;
        if (reply.ok)
            take(now, reply.body.value(QStringLiteral("rev")).toInt(), Kept::read(reply.body.value(QStringLiteral("body")).toObject()));
        else if (reply.status == 404)
            take(now, 0, {});
        // Anything else: not reached. The next change, or the next sign-in, tries again.
    });
}

void AccountSync::push(const QString& key)
{
    const auto found = m_states.find(key);
    if (found == m_states.end() || !m_enabled || !m_service->signedIn() || m_account != m_service->id())
        return;
    State& state = found.value();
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
            save(now);
        } else if (reply.status == 409 && now.tries < 3) {
            // Another PC was first. Its copy and this one are put together and sent again.
            ++now.tries;
            const QJsonObject current = reply.body.value(QStringLiteral("current")).toObject();
            take(now, current.value(QStringLiteral("rev")).toInt(), Kept::read(current.value(QStringLiteral("body")).toObject()));
            return;
        }
        if (now.again) {
            now.again = false;
            push(key);
        }
    });
}

}  // namespace PortalAccount
