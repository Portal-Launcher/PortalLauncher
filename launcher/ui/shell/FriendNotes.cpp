// SPDX-License-Identifier: GPL-3.0-only
#include "FriendNotes.h"

#include <QJsonArray>

#include <algorithm>

#include "Application.h"
#include "ShellStore.h"
#include "portalaccount/AccountSync.h"
#include "portalaccount/Service.h"

namespace Portal {

namespace {

const QString kStored = QStringLiteral("friendNotes");
// Short, because the whole document travels when one of them changes.
const QString kFavorite = QStringLiteral("f");
const QString kNick = QStringLiteral("n");
const QString kLabels = QStringLiteral("l");
const QString kBell = QStringLiteral("b");
const QString kNotOffered = QStringLiteral("no:");
const QString kHidden = QStringLiteral("h");

QString tidy(const QString& text, int length)
{
    return text.simplified().left(length).trimmed();
}

// One entry for each thing noted about each person, "<who>/<what>". The account keeps the newest of every entry, so a
// star given on one PC and a name given on another at the same time both stay.
QJsonObject eachByItself(const QJsonObject& people)
{
    QJsonObject out;
    for (auto who = people.begin(); who != people.end(); ++who) {
        const QJsonObject one = who.value().toObject();
        for (auto what = one.begin(); what != one.end(); ++what)
            out.insert(who.key() + QLatin1Char('/') + what.key(), what.value());
    }
    return out;
}

void put(QJsonObject& people, const QString& entry, const QJsonValue& value)
{
    const qsizetype cut = entry.lastIndexOf(QLatin1Char('/'));
    if (cut <= 0)
        return;
    QJsonObject one = people.value(entry.left(cut)).toObject();
    one.insert(entry.mid(cut + 1), value);
    people.insert(entry.left(cut), one);
}

}  // namespace

FriendNotes* FriendNotes::on(Store* store)
{
    static QPointer<FriendNotes> one;
    // Another store is another data folder, which only tests and scripted runs have in one process.
    if (one && one->m_store != store) {
        one->deleteLater();
        one = nullptr;
    }
    if (!one)
        one = new FriendNotes(store);
    return one;
}

FriendNotes::FriendNotes(Store* store) : QObject(store), m_store(store)
{
    followAccount();
}

void FriendNotes::followAccount()
{
    // Without the launcher around it, as in a test, these are only notes in a file.
    if (!APPLICATION_DYN || !PortalAccount::Service::available())
        return;
    auto* service = PortalAccount::Service::get();
    auto* sync = new PortalAccount::AccountSync(service, this);
    PortalAccount::AccountSync::Source source;
    source.key = QStringLiteral("people");
    // The player wrote these about people on purpose, like a pack they saved: not one of the launcher's settings.
    source.always = true;
    source.chosen = true;
    source.read = [this, service] { return service->signedIn() ? eachByItself(all(service->id())) : QJsonObject(); };
    source.apply = [this, service](const QJsonObject& news) {
        if (!service->signedIn())
            return;
        QJsonObject now = all(service->id());
        for (auto it = news.begin(); it != news.end(); ++it)
            put(now, it.key(), it.value());
        write(service->id(), now);
    };
    sync->add(source);
    connect(this, &FriendNotes::changed, sync, [sync] { sync->touched(QStringLiteral("people")); });
}

void FriendNotes::setAccount(const QString& accountId)
{
    if (accountId == m_account)
        return;
    m_account = accountId;
    emit changed();
}

QJsonObject FriendNotes::all(const QString& accountId) const
{
    return m_store && !accountId.isEmpty() ? m_store->value(kStored).toObject().value(accountId).toObject() : QJsonObject();
}

void FriendNotes::write(const QString& accountId, const QJsonObject& all)
{
    if (!m_store || accountId.isEmpty())
        return;
    QJsonObject stored = m_store->value(kStored).toObject();
    if (stored.value(accountId).toObject() == all)
        return;
    stored.insert(accountId, all);
    m_store->setValue(kStored, stored);
    emit changed();
}

void FriendNotes::change(const QString& userId, const QString& field, const QJsonValue& value)
{
    if (userId.isEmpty() || m_account.isEmpty())
        return;
    QJsonObject now = all(m_account);
    QJsonObject one = now.value(userId).toObject();
    // Taken off again, it stays there as nothing: that has to reach the other PCs as well.
    if (value.isUndefined() && !one.contains(field))
        return;
    one.insert(field, value.isUndefined() ? QJsonValue(QJsonValue::Null) : value);
    now.insert(userId, one);
    write(m_account, now);
}

QStringList FriendNotes::labels() const
{
    QStringList out;
    const QJsonObject everybody = all(m_account);
    for (const QJsonValue& one : everybody) {
        for (const QJsonValue& label : one.toObject().value(kLabels).toArray()) {
            if (const QString text = label.toString(); !text.isEmpty() && !out.contains(text, Qt::CaseInsensitive))
                out.append(text);
        }
    }
    out.sort(Qt::CaseInsensitive);
    return out;
}

int FriendNotes::favorites() const
{
    const QJsonObject everybody = all(m_account);
    return static_cast<int>(std::count_if(everybody.begin(), everybody.end(), [](const QJsonValue& one) { return one.toObject().value(kFavorite).toBool(); }));
}

QVariantMap FriendNotes::of(const QString& userId) const
{
    const QJsonObject one = all(m_account).value(userId).toObject();
    QStringList labels;
    // Shortened again here: another PC's Portal, or a hand in the file, may have kept a longer one.
    for (const QJsonValue& label : one.value(kLabels).toArray()) {
        if (const QString text = tidy(label.toString(), kLabelLength); !text.isEmpty() && labels.size() < kLabelsEach)
            labels.append(text);
    }
    return { { QStringLiteral("favorite"), one.value(kFavorite).toBool() },
             { QStringLiteral("nick"), tidy(one.value(kNick).toString(), kNameLength) },
             { QStringLiteral("labels"), labels },
             { QStringLiteral("bell"), one.value(kBell).toBool() } };
}

void FriendNotes::setFavorite(const QString& userId, bool on)
{
    change(userId, kFavorite, on ? QJsonValue(true) : QJsonValue(QJsonValue::Undefined));
}

void FriendNotes::setNick(const QString& userId, const QString& nick)
{
    const QString text = tidy(nick, kNameLength);
    change(userId, kNick, text.isEmpty() ? QJsonValue(QJsonValue::Undefined) : QJsonValue(text));
}

void FriendNotes::setLabels(const QString& userId, const QStringList& labels)
{
    const QStringList known = this->labels();
    QStringList kept;
    for (const QString& label : labels) {
        QString text = tidy(label, kLabelLength);
        // "school" typed where "School" is already in use is the same label.
        for (const QString& other : known) {
            if (other.compare(text, Qt::CaseInsensitive) == 0)
                text = other;
        }
        if (!text.isEmpty() && !kept.contains(text, Qt::CaseInsensitive) && kept.size() < kLabelsEach)
            kept.append(text);
    }
    kept.sort(Qt::CaseInsensitive);
    change(userId, kLabels, kept.isEmpty() ? QJsonValue(QJsonValue::Undefined) : QJsonValue(QJsonArray::fromStringList(kept)));
}

void FriendNotes::setBell(const QString& userId, bool on)
{
    change(userId, kBell, on ? QJsonValue(true) : QJsonValue(QJsonValue::Undefined));
}

void FriendNotes::notThisPlayer(const QString& uuid, bool hidden)
{
    if (!uuid.isEmpty())
        change(kNotOffered + uuid, kHidden, hidden ? QJsonValue(true) : QJsonValue(QJsonValue::Undefined));
}

bool FriendNotes::isNotOffered(const QString& uuid) const
{
    return all(m_account).value(kNotOffered + uuid).toObject().value(kHidden).toBool();
}

}  // namespace Portal
