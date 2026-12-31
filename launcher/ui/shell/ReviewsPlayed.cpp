// SPDX-License-Identifier: GPL-3.0-only
// Once for each account: what the player has spent the most time with, on one page with a thumb each. Portal knew how long
// everything was played long before anybody could say what they think of it.
#include "ReviewsBackend.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>

#include <algorithm>

#include "DiscoverBackend.h"
#include "InstanceItem.h"
#include "NoticesBackend.h"
#include "PlayedWith.h"
#include "ShellLibrary.h"
#include "StorefrontBackend.h"
#include "discover/DiscoverMatch.h"
#include "portalaccount/Service.h"

namespace Portal {

namespace {

const QString kFrom = QStringLiteral("reviews.played.from");
const QString kDone = QStringLiteral("reviews.played.done");
const QString kRows = QStringLiteral("reviews.played.rows");
const QString kNotice = QStringLiteral("rate.played");

constexpr qint64 kDay = 24LL * 3600 * 1000;
constexpr int kSpread = 14;
constexpr int kPacks = 4;
constexpr int kAtMost = 10;
constexpr int kLeast = 5;

bool aLibrary(const QVariantMap& hit)
{
    const QStringList categories = hit.value(QStringLiteral("categories")).toStringList();
    return std::any_of(categories.cbegin(), categories.cend(), [](const QString& one) { return one.startsWith(QLatin1String("library")); });
}

}  // namespace

// The notice outlives a restart, and so does what it is about.
void ReviewsBackend::readToRate()
{
    m_toRate = PortalAccount::Service::get()->box().note(m_account, kRows).toArray().toVariantList();
    for (const QVariant& row : std::as_const(m_toRate)) {
        const QVariantMap hit = row.toMap().value(QStringLiteral("hit")).toMap();
        m_discover->know(hit);
    }
}

void ReviewsBackend::ratedPlayed()
{
    PortalAccount::Service::get()->box().setNote(m_account, kRows, QJsonValue());
}

void ReviewsBackend::askAboutPlayed()
{
    PortalAccount::Service* at = PortalAccount::Service::get();
    if (!available() || !thumbs() || m_account.isEmpty() || at->box().note(m_account, kDone).toBool())
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    qint64 from = static_cast<qint64>(at->box().note(m_account, kFrom).toDouble());
    if (from <= 0) {
        // Not everybody on the day of the update: each account has a day of its own within two weeks.
        const QByteArray hash = QCryptographicHash::hash(m_account.toUtf8(), QCryptographicHash::Sha1);
        from = now + static_cast<quint8>(hash.at(0)) % kSpread * kDay;
        at->box().setNote(m_account, kFrom, static_cast<double>(from));
    }
    if (now < from || !m_library->mayAsk(kNotice))
        return;
    // Nothing that has an answer already is asked about.
    if (!m_mineKnown) {
        loadMine();
        return;
    }
    if (!m_played->record().begun()) {
        m_played->beginSoon(m_discover);
        return;
    }

    struct Found {
        QString key;
        qint64 seconds = 0;
    };
    const auto byTime = [](const Found& a, const Found& b) { return a.seconds > b.seconds; };
    const auto enough = [this](const QString& key, const QString& type) {
        const QVariantMap hit{ { "id", key }, { "type", type } };
        return played(hit).value(QStringLiteral("left")).toInt() == 0 && mine(hit).value(QStringLiteral("answer")).toInt() == 0;
    };
    QHash<QString, qint64> packs;
    QHash<QString, qint64> mods;
    for (const InstanceItem* item : m_library->instances()) {
        const QVariantMap pack = item->pack();
        const QString type = pack.value(QStringLiteral("type")).toString();
        const QString project = pack.value(QStringLiteral("project")).toString();
        if (!project.isEmpty() && (type == QLatin1String("modrinth") || type == QLatin1String("flame"))) {
            const QString key = type == QLatin1String("flame") ? Discovery::projectKey(QStringLiteral("curseforge"), project) : project;
            packs[key] = m_played->record().of(key).seconds;
            continue;
        }
        // Only where the player chose the mods themselves.
        for (const Discovery::Installed& one : m_discover->contentOf(item->instanceId())) {
            if (!one.off && one.type == QLatin1String("mod"))
                mods[one.key] = m_played->record().of(one.key).seconds;
        }
    }
    const auto sorted = [&](const QHash<QString, qint64>& all, const QString& type, int most) {
        QList<Found> list;
        for (auto it = all.cbegin(); it != all.cend(); ++it)
            list.append({ it.key(), it.value() });
        std::sort(list.begin(), list.end(), byTime);
        QStringList keys;
        for (const Found& one : std::as_const(list)) {
            if (keys.size() >= most)
                break;
            if (enough(one.key, type))
                keys.append(one.key);
        }
        return keys;
    };
    const QStringList packKeys = sorted(packs, QStringLiteral("modpack"), kPacks);
    // Some of these turn out to be libraries, which nobody has an opinion on.
    const QStringList modKeys = sorted(mods, QStringLiteral("mod"), 3 * kAtMost);
    if (packKeys.size() + modKeys.size() < kLeast)
        return;

    const QString account = m_account;
    m_store->resolve(this, packKeys, QStringLiteral("modpack"), [this, account, packKeys, modKeys](const QHash<QString, QVariantMap>& packHits) {
        m_store->resolve(this, modKeys, QStringLiteral("mod"), [this, account, packKeys, modKeys, packHits](const QHash<QString, QVariantMap>& modHits) {
            if (account != m_account || !m_library->mayAsk(kNotice))
                return;
            QVariantList rows;
            QStringList taken;
            const auto put = [&](const QVariantMap& hit) {
                const QString also = hit.value(QStringLiteral("alsoId")).toString();
                if (hit.isEmpty() || rows.size() >= kAtMost || taken.contains(hit.value(QStringLiteral("id")).toString()))
                    return;
                taken << hit.value(QStringLiteral("id")).toString() << also;
                m_hits.insert(hit.value(QStringLiteral("id")).toString(), hit);
                m_discover->know(hit);
                rows.append(QVariantMap{ { "hit", hit },
                                         { "name", hit.value(QStringLiteral("title")) },
                                         { "icon", hit.value(QStringLiteral("icon")).toString() },
                                         { "author", hit.value(QStringLiteral("author")) },
                                         { "rated", false },
                                         { "helper", false } });
            };
            for (const QString& key : packKeys)
                put(packHits.value(key));
            for (const QString& key : modKeys) {
                if (!aLibrary(modHits.value(key)))
                    put(modHits.value(key));
            }
            if (rows.size() < kLeast)
                return;
            m_toRate = rows;
            m_library->asked(kNotice);
            PortalAccount::Service::get()->box().setNote(m_account, kDone, true);
            PortalAccount::Service::get()->box().setNote(m_account, kRows, QJsonArray::fromVariantList(rows));
            bump();
            Notices::Notice notice;
            notice.key = kNotice;
            notice.stamp = m_account;
            notice.act = Notices::Act::See;
            notice.weight = Notices::Weight::Soon;
            notice.icon = QStringLiteral("thumbs-up");
            notice.title = tr("Would you recommend what you've played?");
            notice.detail = tr("%n things you spent the most time with, one press each.", nullptr, static_cast<int>(rows.size()));
            notice.button = tr("Show them");
            notice.action = kNotice;
            notice.until = QDateTime::currentMSecsSinceEpoch() + kSpread * kDay;
            NoticeCentre::tell(notice);
        });
    });
}

}  // namespace Portal
