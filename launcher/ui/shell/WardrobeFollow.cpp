// SPDX-License-Identifier: GPL-3.0-only
#include "WardrobeFollow.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QJsonArray>
#include <QRegularExpression>
#include <QtConcurrent>

#include <algorithm>
#include <utility>

#include "Application.h"
#include "InstanceList.h"
#include "ShellWindow.h"
#include "TogetherBackend.h"
#include "WardrobeBackend.h"
#include "minecraft/MinecraftInstance.h"
#include "portalaccount/AccountSync.h"
#include "portalaccount/Later.h"
#include "portalaccount/SavedPacks.h"
#include "portalaccount/Service.h"
#include "portalaccount/Worlds.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#include "wardrobe/OutfitStore.h"
#include "wardrobe/SkinImports.h"
#include "wardrobe/WardrobeKept.h"

namespace Portal {

namespace {

using PortalAccount::Reply;
using PortalAccount::Service;
namespace Kept = Wardrobe::OnAccount;

QString str(const char* text)
{
    return QString::fromLatin1(text);
}

const char* const kRecord = "wardrobe:here";
// So many skins are put in place before the window gets its turn again.
constexpr int kAtOnce = 12;
// A picture file larger than this is written anew: painting programs put a lot beside the pixels.
constexpr qint64 kPlainBytes = 16 * 1024;

qint64 nowMs()
{
    return QDateTime::currentMSecsSinceEpoch();
}

QJsonObject noteOf(const char* name)
{
    return Service::get()->box().note(Service::get()->id(), str(name)).toObject();
}

void setNoteOf(const char* name, const QJsonObject& value)
{
    Service::get()->box().setNote(Service::get()->id(), str(name), value.isEmpty() ? QJsonValue() : QJsonValue(value));
}

// What an instance is on every PC: the pack it was made from, or the list it was saved to the account as.
QStringList identitiesOf(const QString& instanceId)
{
    QStringList out;
    if (auto* instance = APPLICATION->instances()->getInstanceById(instanceId)) {
        const PortalAccount::Game game = PortalAccount::gameOf(instance);
        if (!game.pack.isEmpty())
            out.append(game.pack.section(QLatin1Char(':'), 0, 1));
    }
    if (out.isEmpty()) {
        for (const char* note : { "packs:got", "packs:here" }) {
            const QJsonObject known = noteOf(note);
            for (auto it = known.begin(); it != known.end() && out.isEmpty(); ++it) {
                if (it.value().toString() == instanceId)
                    out.append(str("saved:") + it.key());
            }
        }
    }
    return out;
}

QStringList instancesOf(const QString& identity)
{
    QStringList out;
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        if (identitiesOf(list->at(i)->id()).contains(identity))
            out.append(list->at(i)->id());
    }
    return out;
}

QStringList strings(const QJsonValue& list)
{
    QStringList out;
    for (const QJsonValue& one : list.toArray())
        out.append(one.toString());
    out.removeAll(QString());
    return out;
}

// Read on a worker. Only the pixels are the skin.
QByteArray plainPicture(const QString& path, const QString& pic)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QByteArray png = file.readAll();
    if (png.size() > kPlainBytes) {
        QByteArray smaller;
        QBuffer buffer(&smaller);
        buffer.open(QIODevice::WriteOnly);
        if (QImage::fromData(png, "PNG").convertToFormat(QImage::Format_ARGB32).save(&buffer, "PNG") && smaller.size() < png.size() && Wardrobe::pictureDigest(smaller) == pic)
            png = smaller;
    }
    // Painted on since it was looked at: that is for the next look.
    return Wardrobe::pictureDigest(png) == pic ? png : QByteArray();
}

}  // namespace

WardrobeFollow* WardrobeFollow::get()
{
    static WardrobeFollow* one = new WardrobeFollow(Service::get());
    return one;
}

void WardrobeFollow::start()
{
    if (Service::available())
        get();
}

WardrobeFollow::WardrobeFollow(QObject* parent) : QObject(parent)
{
    m_scanSoon.setSingleShot(true);
    m_scanSoon.setInterval(1500);
    connect(&m_scanSoon, &QTimer::timeout, this, &WardrobeFollow::scan);
    if (!Service::available())
        return;
    connect(Service::get(), &Service::stateChanged, this, [this] {
        m_files.clear();
        m_missing.clear();
        if (Service::get()->signedIn() && m_wardrobe)
            m_scanSoon.start();
        emit changed();
    });
    if (const auto keep = APPLICATION->settings()->getSetting("PortalKeepSettings"))
        connect(keep.get(), &Setting::SettingChanged, this, [this] {
            attach();
            emit changed();
        });
    if (InstanceList* list = APPLICATION->instances())
        connect(list, &QAbstractItemModel::rowsInserted, this, [this] { m_scanSoon.start(); });
    // Reading the skins folder can wait until the window has long been up. After that a look now and then picks up what
    // could not be sent or fetched before.
    m_clock.setSingleShot(true);
    connect(&m_clock, &QTimer::timeout, this, [this] {
        m_clock.start(30 * 60 * 1000);
        attach();
    });
    m_clock.start(40 * 1000);
}

bool WardrobeFollow::on() const
{
    return Service::get()->signedIn() && APPLICATION->settings()->get("PortalKeepSettings").toBool();
}

bool WardrobeFollow::idle() const
{
    return Service::get()->playingInstance().isEmpty();
}

bool WardrobeFollow::full() const
{
    return Service::available() && Service::get()->signedIn() && !noteOf("wardrobe:full").isEmpty();
}

QJsonObject WardrobeFollow::record() const
{
    return noteOf(kRecord);
}

void WardrobeFollow::setRecord(const QJsonObject& record)
{
    setNoteOf(kRecord, record);
}

QJsonObject WardrobeFollow::there()
{
    return noteOf("sync:wardrobe").value(str("values")).toObject();
}

QStringList WardrobeFollow::files()
{
    QStringList out;
    const QJsonObject all = there();
    for (auto it = all.begin(); it != all.end(); ++it) {
        const QString file = it.value().toObject().value(str("in")).toString();
        if (!file.isEmpty() && !out.contains(file))
            out.append(file);
    }
    return out;
}

// ---- what is here -----------------------------------------------------------

void WardrobeFollow::attach()
{
    if (!on())
        return;
    if (!m_wardrobe) {
        Window* window = Window::active();
        m_wardrobe = window ? window->wardrobe() : nullptr;
        if (!m_wardrobe)
            return;
        connect(m_wardrobe, &WardrobeBackend::skinsChanged, &m_scanSoon, qOverload<>(&QTimer::start));
        connect(m_wardrobe, &WardrobeBackend::outfitsChanged, &m_scanSoon, qOverload<>(&QTimer::start));
        connect(m_wardrobe, &WardrobeBackend::skinsGone, this, &WardrobeFollow::gone);
        connect(m_wardrobe, &WardrobeBackend::skinRenamed, this, [this](const QString& from, const QString& to) {
            QJsonObject all = record();
            QJsonObject skins = all.value(str("skins")).toObject();
            for (auto it = skins.begin(); it != skins.end(); ++it) {
                QJsonObject one = it.value().toObject();
                if (one.value(str("local")).toString() != from)
                    continue;
                one.insert(str("local"), to);
                one.remove(str("named"));
                it.value() = one;
            }
            all.insert(str("skins"), skins);
            setRecord(all);
        });
        connect(m_wardrobe->outfitStore(), &Wardrobe::OutfitStore::removed, this, &WardrobeFollow::outfitGone);
    }
    m_scanSoon.start();
}

void WardrobeFollow::scan()
{
    if (!on() || !m_wardrobe)
        return;
    if (m_scanning || m_working) {
        m_again = true;
        return;
    }
    // Which pack an outfit belongs to is only known once the library is there.
    if (!m_wardrobe->settled() || !APPLICATION->instances()->isLoaded()) {
        m_scanSoon.start();
        return;
    }
    QList<Skin> skins;
    QList<std::pair<QString, QString>> unknown;
    for (const WardrobeBackend::Saved& one : m_wardrobe->saved()) {
        const QFileInfo file(one.path);
        const QString mark = QString::number(file.lastModified().toMSecsSinceEpoch()) + QLatin1Char(':') + QString::number(file.size());
        const auto known = m_pics.constFind(one.path);
        const bool same = known != m_pics.constEnd() && known->first == mark;
        if (!same)
            unknown.append({ one.path, mark });
        skins.append({ one.name, one.path, same ? known->second : QString(), one.slim, one.capeId, one.favourite, one.added });
    }
    m_scanning = true;
    using Found = QHash<QString, QPair<QString, QString>>;
    auto* watcher = new QFutureWatcher<Found>(this);
    connect(watcher, &QFutureWatcher<Found>::finished, this, [this, watcher, skins]() mutable {
        watcher->deleteLater();
        m_scanning = false;
        m_pics.insert(watcher->result());
        for (Skin& one : skins) {
            if (one.pic.isEmpty())
                one.pic = m_pics.value(one.path).second;
        }
        // One that is no picture is no skin either.
        skins.removeIf([](const Skin& one) { return one.pic.isEmpty(); });
        scanned(skins);
        if (std::exchange(m_again, false))
            m_scanSoon.start();
    });
    watcher->setFuture(QtConcurrent::run([unknown] {
        Found out;
        for (const auto& [path, mark] : unknown) {
            QFile file(path);
            out.insert(path, { mark, file.open(QIODevice::ReadOnly) ? Wardrobe::pictureDigest(file.readAll()) : QString() });
        }
        return out;
    }));
}

void WardrobeFollow::scanned(const QList<Skin>& skins)
{
    if (!on() || !m_wardrobe)
        return;
    Service* service = Service::get();
    m_skins = skins;
    QJsonObject all = record();
    if (!all.contains(str("seen")))
        all.insert(str("seen"), static_cast<double>(nowMs()));
    QJsonObject mine = all.value(str("skins")).toObject();
    QJsonObject gone = all.value(str("gone")).toObject();
    QSet<QString> others;
    for (const QString& other : service->box().accounts()) {
        if (other == service->id())
            continue;
        const QJsonObject theirs = service->box().note(other, str(kRecord)).toObject().value(str("skins")).toObject();
        for (const QJsonValue& one : theirs)
            others.insert(one.toObject().value(str("local")).toString());
    }

    QHash<QString, QString> idOf;  // by the name here
    QSet<QString> present;
    for (const Skin& one : skins)
        present.insert(one.name);
    for (auto it = mine.begin(); it != mine.end(); ++it)
        idOf.insert(it.value().toObject().value(str("local")).toString(), it.key());
    const QJsonObject account = there();
    const auto taken = [&](const QString& id) { return mine.contains(id) || (account.contains(Kept::skinField(id)) && !Kept::isGone(account.value(Kept::skinField(id)))); };

    for (const Skin& one : skins) {
        if (const QString id = idOf.value(one.name); !id.isEmpty()) {
            QJsonObject entry = mine.value(id).toObject();
            if (entry.value(str("pic")).toString() != one.pic) {
                entry.insert(str("pic"), one.pic);
                entry.remove(str("in"));
                mine.insert(id, entry);
            }
            continue;
        }
        if (others.contains(one.name))
            continue;
        QString id;
        // Renamed in the folder itself: the same picture, and the old name is not there any more.
        for (auto it = mine.begin(); it != mine.end() && id.isEmpty(); ++it) {
            const QJsonObject entry = it.value().toObject();
            if (entry.value(str("pic")).toString() == one.pic && !present.contains(entry.value(str("local")).toString()))
                id = it.key();
        }
        // Taken back out of the bin.
        for (auto it = gone.begin(); it != gone.end() && id.isEmpty(); ++it) {
            if (!Kept::skinOf(it.key()).isEmpty() && it.value().toString() == one.pic)
                id = Kept::skinOf(it.key());
        }
        // The other PC has the very same one, whatever it is called there.
        const QString plain = one.pic.left(24);
        if (id.isEmpty() && !mine.contains(plain) && account.value(Kept::skinField(plain)).toObject().value(str("pic")).toString() == one.pic)
            id = plain;
        if (id.isEmpty())
            id = Kept::freshSkinId(one.pic, one.name, taken);
        gone.remove(Kept::skinField(id));
        QJsonObject entry = mine.value(id).toObject();
        entry.insert(str("local"), one.name);
        entry.insert(str("pic"), one.pic);
        if (!entry.contains(str("at")))
            entry.insert(str("at"), static_cast<double>(one.added));
        entry.remove(str("named"));
        mine.insert(id, entry);
        idOf.insert(one.name, id);
    }

    QJsonObject outfits = all.value(str("outfits")).toObject();
    QSet<QString> known;
    for (const QJsonValue& one : std::as_const(outfits))
        known.insert(one.toObject().value(str("local")).toString());
    for (const Wardrobe::Outfit& outfit : m_wardrobe->outfitStore()->outfits()) {
        const QString skin = idOf.value(outfit.skin);
        if (known.contains(outfit.id) || skin.isEmpty())
            continue;
        const QString id = Kept::freshOutfitId(skin, outfit.name, [&outfits](const QString& one) { return outfits.contains(one); });
        gone.remove(Kept::outfitField(id));
        outfits.insert(id, QJsonObject{ { str("local"), outfit.id } });
    }
    for (auto it = outfits.begin(); it != outfits.end(); ++it) {
        QJsonObject entry = it.value().toObject();
        const Wardrobe::Outfit* outfit = m_wardrobe->outfitStore()->find(entry.value(str("local")).toString());
        QJsonObject ties;
        for (const QString& instance : outfit ? outfit->instances : QStringList()) {
            const QStringList known = identitiesOf(instance);
            if (!known.isEmpty())
                ties.insert(instance, known.first());
            else if (const QJsonValue before = entry.value(str("ties")).toObject().value(instance); before.isString())
                ties.insert(instance, before);
        }
        if (ties.isEmpty())
            entry.remove(str("ties"));
        else
            entry.insert(str("ties"), ties);
        it.value() = entry;
    }
    // One that could not be put in place before, because its picture was not to be had or the disk was full.
    if (m_scannedFor != service->id()) {
        QStringList coming = strings(all.value(str("coming")));
        for (auto it = account.begin(); it != account.end(); ++it) {
            const QString skin = Kept::skinOf(it.key());
            const bool here = skin.isEmpty() ? outfits.contains(Kept::outfitOf(it.key())) : mine.contains(skin);
            const bool ours = !skin.isEmpty() || !Kept::outfitOf(it.key()).isEmpty();
            if (ours && !here && !gone.contains(it.key()) && !Kept::isGone(it.value()) && Kept::readable(it.value()) && !coming.contains(it.key()))
                coming.append(it.key());
        }
        all.insert(str("coming"), QJsonArray::fromStringList(coming));
    }

    all.insert(str("skins"), mine);
    all.insert(str("outfits"), outfits);
    all.insert(str("gone"), gone);
    setRecord(all);
    tie();

    if (m_scannedFor != service->id()) {
        m_scannedFor = service->id();
        // Only now is there something to compare with what the account has.
        PortalAccount::AccountSync::Source source;
        source.key = str("wardrobe");
        source.ready = [this] { return m_wardrobe && m_scannedFor == Service::get()->id(); };
        source.read = [this] { return read(); };
        source.apply = [this](const QJsonObject& changed) { apply(changed); };
        source.heard = [this] {
            m_kept = true;
            QTimer::singleShot(0, this, &WardrobeFollow::work);
        };
        m_kept = false;
        Together::keep(source);
    } else {
        Together::kept(str("wardrobe"));
    }
    work();
    upload();
}

void WardrobeFollow::gone(const QStringList& names)
{
    if (!on())
        return;
    QJsonObject all = record();
    QJsonObject mine = all.value(str("skins")).toObject();
    QJsonObject gone = all.value(str("gone")).toObject();
    for (const QString& id : mine.keys()) {
        const QJsonObject entry = mine.value(id).toObject();
        if (!names.contains(entry.value(str("local")).toString()))
            continue;
        gone.insert(Kept::skinField(id), entry.value(str("pic")));
        mine.remove(id);
    }
    all.insert(str("skins"), mine);
    all.insert(str("gone"), gone);
    setRecord(all);
    Together::kept(str("wardrobe"));
}

void WardrobeFollow::outfitGone(const QString& local)
{
    // Its number may be the next outfit's, so this is noted for whoever it belongs to, signed in or not.
    Service* service = Service::get();
    for (const QString& account : service->box().accounts()) {
        QJsonObject all = service->box().note(account, str(kRecord)).toObject();
        QJsonObject outfits = all.value(str("outfits")).toObject();
        QJsonObject gone = all.value(str("gone")).toObject();
        bool found = false;
        for (const QString& id : outfits.keys()) {
            if (outfits.value(id).toObject().value(str("local")).toString() != local)
                continue;
            outfits.remove(id);
            gone.insert(Kept::outfitField(id), true);
            found = true;
        }
        if (!found)
            continue;
        all.insert(str("outfits"), outfits);
        all.insert(str("gone"), gone);
        service->box().setNote(account, str(kRecord), all);
    }
}

// ---- there ------------------------------------------------------------------

QJsonObject WardrobeFollow::read() const
{
    QJsonObject out;
    const QJsonObject all = record();
    const QJsonObject account = there();
    const QJsonObject mine = all.value(str("skins")).toObject();
    const QStringList coming = strings(all.value(str("coming")));

    QHash<QString, const Skin*> byName;
    for (const Skin& one : m_skins)
        byName.insert(one.name, &one);
    QList<Kept::Skin> candidates;
    QHash<QString, QString> idOf;
    for (auto it = mine.begin(); it != mine.end(); ++it) {
        const QString local = it.value().toObject().value(str("local")).toString();
        idOf.insert(local, it.key());
        if (const Skin* one = byName.value(local))
            candidates.append({ it.key(), one->favourite, static_cast<qint64>(it.value().toObject().value(str("at")).toDouble()) });
    }
    const QStringList chosen = Kept::chosen(candidates);
    const QSet<QString> goes(chosen.cbegin(), chosen.cend());

    for (auto it = mine.begin(); it != mine.end(); ++it) {
        const QString field = Kept::skinField(it.key());
        const QJsonObject entry = it.value().toObject();
        const Skin* one = byName.value(entry.value(str("local")).toString());
        const QJsonObject had = account.value(field).toObject();
        const bool known = !had.isEmpty() && !Kept::isGone(had);
        if (!one || coming.contains(field) || (!known && !goes.contains(it.key())))
            continue;
        // A newer Portal may have put more in there; that stays.
        QJsonObject value = known ? had : QJsonObject();
        const QString pic = entry.value(str("pic")).toString();
        if (!known || had.value(str("pic")).toString() != pic) {
            const QString file = entry.value(str("in")).toString();
            // The picture goes first. Until it is there nobody could do anything with the rest.
            if (file.isEmpty() && !known)
                continue;
            if (!file.isEmpty()) {
                value.insert(str("pic"), pic);
                value.insert(str("in"), file);
            }
        }
        // Another name here only because that one was taken is not a new name.
        value.insert(str("name"), entry.contains(str("named")) ? entry.value(str("named")) : QJsonValue(one->name));
        value.insert(str("slim"), one->slim);
        value.insert(str("cape"), one->capeId);
        value.insert(str("fav"), one->favourite);
        if (!known)
            value.insert(str("at"), entry.value(str("at")));
        out.insert(field, value);
    }

    const QJsonObject outfits = all.value(str("outfits")).toObject();
    for (auto it = outfits.begin(); m_wardrobe && it != outfits.end(); ++it) {
        const QString field = Kept::outfitField(it.key());
        const Wardrobe::Outfit* outfit = m_wardrobe->outfitStore()->find(it.value().toObject().value(str("local")).toString());
        const QString skin = outfit ? idOf.value(outfit->skin) : QString();
        if (!outfit || skin.isEmpty() || coming.contains(field) || (!out.contains(Kept::skinField(skin)) && !account.contains(Kept::skinField(skin))))
            continue;
        QStringList packs = strings(it.value().toObject().value(str("waiting")));
        const QJsonObject ties = it.value().toObject().value(str("ties")).toObject();
        for (const QString& instance : outfit->instances) {
            // One that was deleted here is still what it was on the other PCs.
            if (APPLICATION->instances()->getInstanceById(instance))
                packs += identitiesOf(instance);
            else if (ties.contains(instance))
                packs.append(ties.value(instance).toString());
        }
        packs.removeDuplicates();
        packs.sort();
        const QJsonObject had = account.value(field).toObject();
        QJsonObject value = Kept::isGone(had) ? QJsonObject() : had;
        value.insert(str("name"), outfit->name);
        value.insert(str("skin"), skin);
        value.insert(str("slim"), outfit->slim);
        value.insert(str("cape"), outfit->capeId);
        value.insert(str("packs"), QJsonArray::fromStringList(packs));
        out.insert(field, value);
    }

    const QJsonObject gone = all.value(str("gone")).toObject();
    for (auto it = gone.begin(); it != gone.end(); ++it) {
        // Only what the account had needs to be said to be gone.
        if (account.contains(it.key()) && !coming.contains(it.key()))
            out.insert(it.key(), Kept::gone());
    }
    // On its way here: until it is, this PC says what the account says.
    for (const QString& field : coming) {
        if (account.contains(field))
            out.insert(field, account.value(field));
    }
    // However many there are, the document stays small enough to be taken.
    qsizetype count = std::count_if(out.begin(), out.end(), [](const QJsonValue& one) { return !Kept::isGone(one); });
    for (const QString& field : out.keys()) {
        if (count <= Kept::kMostFields)
            break;
        if (account.contains(field))
            continue;
        out.remove(field);
        --count;
    }
    return out;
}

void WardrobeFollow::apply(const QJsonObject& changed)
{
    QJsonObject all = record();
    QStringList coming = strings(all.value(str("coming")));
    for (auto it = changed.begin(); it != changed.end(); ++it) {
        if ((Kept::skinOf(it.key()).isEmpty() && Kept::outfitOf(it.key()).isEmpty()) || !Kept::readable(it.value()))
            continue;
        if (!coming.contains(it.key()))
            coming.append(it.key());
    }
    all.insert(str("coming"), QJsonArray::fromStringList(coming));
    setRecord(all);
}

// Puts in place what came from the account, some at a time: what is gone first, then skins, then the outfits made of them.
void WardrobeFollow::work()
{
    if (m_fetching)
        return;
    if (!on() || !m_wardrobe || !m_wardrobe->settled() || m_scannedFor != Service::get()->id() || m_scanning) {
        rest();
        return;
    }
    QStringList coming = strings(record().value(str("coming")));
    if (coming.isEmpty()) {
        m_files.clear();
        rest();
        return;
    }
    m_working = true;
    const QJsonObject account = there();
    std::stable_sort(coming.begin(), coming.end(), [&account](const QString& a, const QString& b) {
        const auto rank = [&account](const QString& field) { return Kept::isGone(account.value(field)) ? 0 : Kept::skinOf(field).isEmpty() ? 2 : 1; };
        return rank(a) < rank(b);
    });
    QStringList done;
    QString wanted;
    m_wardrobe->inOneGo([&] {
        for (const QString& field : std::as_const(coming)) {
            if (done.size() >= kAtOnce)
                break;
            const QJsonObject value = account.value(field).toObject();
            const QString skin = Kept::skinOf(field);
            if (Kept::isGone(value) || value.isEmpty()) {
                const QJsonObject all = record();
                const QString local = all.value(str(skin.isEmpty() ? "outfits" : "skins")).toObject().value(skin.isEmpty() ? Kept::outfitOf(field) : skin).toObject().value(str("local")).toString();
                if (!local.isEmpty() && Kept::isGone(value)) {
                    if (skin.isEmpty())
                        m_wardrobe->outfitStore()->remove(local);  // noted by outfitGone()
                    else if (m_wardrobe->takeOut(local))
                        gone({ local });
                }
                done.append(field);
                continue;
            }
            if (skin.isEmpty()) {
                // Its skin is still on its way, or was not to be had: with the skin it comes too.
                const QString of = Kept::skinField(value.value(str("skin")).toString());
                if (!wanted.isEmpty() && coming.contains(of) && !done.contains(of))
                    continue;
                takeOutfit(Kept::outfitOf(field), value);
                done.append(field);
                continue;
            }
            // Whether the picture has to be fetched: not when it is here already.
            const QString pic = value.value(str("pic")).toString();
            const QString file = value.value(str("in")).toString();
            const bool here = record().value(str("skins")).toObject().value(skin).toObject().value(str("pic")).toString() == pic || !twinOf(skin, pic).isEmpty();
            if (here) {
                takeSkin(skin, value, {});
                done.append(field);
            } else if (m_missing.contains(file)) {
                done.append(field);
            } else if (m_files.contains(file)) {
                const QByteArray png = Kept::pictureIn(m_files.value(file), pic);
                if (!png.isEmpty())
                    takeSkin(skin, value, png);
                done.append(field);
            } else if (wanted.isEmpty()) {
                wanted = file;
            }
        }
    });
    settleWork(done);
    if (!wanted.isEmpty() && done.isEmpty()) {
        fetch(wanted);
        return;
    }
    if (done.isEmpty()) {
        rest();
        return;
    }
    QTimer::singleShot(30, this, &WardrobeFollow::work);
}

void WardrobeFollow::rest()
{
    // What changed while it worked has not been looked at yet.
    if (std::exchange(m_working, false) && std::exchange(m_again, false))
        m_scanSoon.start();
}

// Those are no longer on their way. What somebody changed here meanwhile is noted before that; where this PC then still has
// something else (the skin that is worn cannot go), that is how it is here and no change to send.
void WardrobeFollow::settleWork(const QStringList& done)
{
    if (done.isEmpty())
        return;
    // The list of what is here is a moment old; what was just put in place belongs in it before anything is compared.
    QList<Skin> now;
    for (const WardrobeBackend::Saved& one : m_wardrobe->saved()) {
        QString pic;
        const QFileInfo file(one.path);
        const QString mark = QString::number(file.lastModified().toMSecsSinceEpoch()) + QLatin1Char(':') + QString::number(file.size());
        if (const auto known = m_pics.constFind(one.path); known != m_pics.constEnd() && known->first == mark)
            pic = known->second;
        now.append({ one.name, one.path, pic, one.slim, one.capeId, one.favourite, one.added });
    }
    m_skins = now;
    Together::kept(str("wardrobe"));
    QJsonObject all = record();
    QStringList coming = strings(all.value(str("coming")));
    coming.removeIf([&done](const QString& field) { return done.contains(field); });
    all.insert(str("coming"), QJsonArray::fromStringList(coming));
    setRecord(all);
    Together::asFound(str("wardrobe"));
}

void WardrobeFollow::fetch(const QString& file)
{
    static const QRegularExpression hash(str("^[0-9a-f]{64}$"));
    if (!hash.match(file).hasMatch()) {
        m_missing.insert(file);
        QTimer::singleShot(0, this, &WardrobeFollow::work);
        return;
    }
    m_fetching = true;
    const QString account = Service::get()->id();
    Service::get()->fetch(this, str("/files/") + file, [this, file, account](const Reply& reply, const QByteArray& bytes) {
        m_fetching = false;
        if (account != Service::get()->id()) {
            rest();
            return;
        }
        if (reply.ok) {
            // One at a time is held: a bundle is up to a megabyte, and the skins in it come one after another.
            m_files.clear();
            m_files.insert(file, bytes);
        } else if (reply.status == 404) {
            m_missing.insert(file);
        } else {
            // Not reached: it stays on its way, and the next look tries again.
            rest();
            return;
        }
        work();
    });
}

QString WardrobeFollow::twinOf(const QString& id, const QString& pic) const
{
    const QJsonObject mine = record().value(str("skins")).toObject();
    if (mine.contains(id))
        return {};
    const QJsonObject account = there();
    for (auto it = mine.begin(); it != mine.end(); ++it) {
        if (it.value().toObject().value(str("pic")).toString() == pic && !account.contains(Kept::skinField(it.key())))
            return it.key();
    }
    return {};
}

bool WardrobeFollow::takeSkin(const QString& id, const QJsonObject& value, const QByteArray& png)
{
    QJsonObject all = record();
    QJsonObject mine = all.value(str("skins")).toObject();
    // The very same skin is here already, under an id the account has never heard of: it is this one.
    if (const QString twin = twinOf(id, value.value(str("pic")).toString()); !twin.isEmpty())
        mine.insert(id, mine.take(twin));
    QJsonObject entry = mine.value(id).toObject();
    QString local = entry.value(str("local")).toString();
    const QString name = value.value(str("name")).toString().left(80);
    const bool slim = value.value(str("slim")).toBool();
    const QString cape = value.value(str("cape")).toString();
    const bool favourite = value.value(str("fav")).toBool();
    const bool here = std::any_of(m_skins.cbegin(), m_skins.cend(), [&local](const Skin& one) { return one.name == local; });
    if (local.isEmpty() || !here) {
        if (png.isEmpty())
            return false;
        local = m_wardrobe->bringIn(name, png, slim, cape, favourite);
        if (local.isEmpty())
            return false;
    } else {
        if (!png.isEmpty() && !m_wardrobe->repaint(local, png))
            return false;
        m_wardrobe->setArmStyle(local, slim);
        m_wardrobe->setCape(local, cape);
        m_wardrobe->setFavorite(local, favourite);
        // One that was called something else because the name was taken here keeps that until it is called anew there.
        if (entry.value(str("named")).toString() != name)
            local = m_wardrobe->nameIt(local, name);
    }
    entry.insert(str("local"), local);
    if (local == name)
        entry.remove(str("named"));
    else
        entry.insert(str("named"), name);
    entry.insert(str("pic"), value.value(str("pic")));
    entry.insert(str("in"), value.value(str("in")));
    entry.insert(str("at"), value.value(str("at")));
    mine.insert(id, entry);
    all.insert(str("skins"), mine);
    QJsonObject gone = all.value(str("gone")).toObject();
    gone.remove(Kept::skinField(id));
    all.insert(str("gone"), gone);
    setRecord(all);
    return true;
}

bool WardrobeFollow::takeOutfit(const QString& id, const QJsonObject& value)
{
    QJsonObject all = record();
    const QString skin = all.value(str("skins")).toObject().value(value.value(str("skin")).toString()).toObject().value(str("local")).toString();
    if (skin.isEmpty())
        return false;
    Wardrobe::OutfitStore* store = m_wardrobe->outfitStore();
    QJsonObject outfits = all.value(str("outfits")).toObject();
    QJsonObject entry = outfits.value(id).toObject();
    QString local = entry.value(str("local")).toString();
    const QString name = value.value(str("name")).toString().left(80);
    const bool slim = value.value(str("slim")).toBool();
    const QString cape = value.value(str("cape")).toString();
    if (local.isEmpty() || !store->find(local)) {
        local = store->add(name, skin, slim, cape).id;
    } else {
        store->rename(local, name);
        store->dress(local, skin, slim, cape);
    }
    // Packs that are here put it on; the others wait for the day they are.
    QStringList instances;
    QStringList waiting;
    for (const QString& pack : strings(value.value(str("packs")))) {
        const QStringList have = instancesOf(pack);
        if (have.isEmpty())
            waiting.append(pack);
        instances += have;
    }
    // Instances of this PC alone that wear it go on doing so.
    if (const Wardrobe::Outfit* outfit = store->find(local)) {
        for (const QString& instance : outfit->instances) {
            if (identitiesOf(instance).isEmpty())
                instances.append(instance);
        }
        QStringList before = outfit->instances;
        instances.removeDuplicates();
        QStringList after = instances;
        before.sort();
        after.sort();
        if (before != after)
            store->assign(local, instances);
    }
    entry.insert(str("local"), local);
    entry.insert(str("waiting"), QJsonArray::fromStringList(waiting));
    outfits.insert(id, entry);
    all = record();
    all.insert(str("outfits"), outfits);
    QJsonObject gone = all.value(str("gone")).toObject();
    gone.remove(Kept::outfitField(id));
    all.insert(str("gone"), gone);
    setRecord(all);
    return true;
}

// A pack came that an outfit was waiting for. An instance that wears another one by now keeps that.
void WardrobeFollow::tie()
{
    if (!m_wardrobe || !APPLICATION->instances()->isLoaded())
        return;
    Wardrobe::OutfitStore* store = m_wardrobe->outfitStore();
    const QJsonObject outfits = record().value(str("outfits")).toObject();
    QJsonObject next = outfits;
    for (auto it = outfits.begin(); it != outfits.end(); ++it) {
        QJsonObject entry = it.value().toObject();
        QStringList waiting = strings(entry.value(str("waiting")));
        const Wardrobe::Outfit* outfit = store->find(entry.value(str("local")).toString());
        if (waiting.isEmpty() || !outfit)
            continue;
        QStringList instances = outfit->instances;
        const qsizetype had = instances.size();
        const qsizetype waited = waiting.size();
        waiting.removeIf([&](const QString& pack) {
            const QStringList have = instancesOf(pack);
            for (const QString& instance : have) {
                if (!store->forInstance(instance))
                    instances.append(instance);
            }
            return !have.isEmpty();
        });
        if (waiting.size() == waited)
            continue;
        const QString local = outfit->id;
        if (instances.size() != had)
            store->assign(local, instances);
        entry.insert(str("waiting"), QJsonArray::fromStringList(waiting));
        next.insert(it.key(), entry);
    }
    if (next == outfits)
        return;
    QJsonObject all = record();
    all.insert(str("outfits"), next);
    setRecord(all);
}

// ---- the pictures -----------------------------------------------------------

void WardrobeFollow::upload()
{
    if (!on() || !m_wardrobe || m_sending || m_working || m_scannedFor != Service::get()->id())
        return;
    QJsonObject all = record();
    QJsonObject mine = all.value(str("skins")).toObject();
    const QJsonObject account = there();
    QList<Kept::Skin> candidates;
    QHash<QString, const Skin*> byId;
    for (auto it = mine.begin(); it != mine.end(); ++it) {
        const QString local = it.value().toObject().value(str("local")).toString();
        for (const Skin& one : std::as_const(m_skins)) {
            if (one.name != local)
                continue;
            byId.insert(it.key(), &one);
            candidates.append({ it.key(), one.favourite, static_cast<qint64>(it.value().toObject().value(str("at")).toDouble()) });
        }
    }
    const QStringList chosen = Kept::chosen(candidates);
    if (const int left = static_cast<int>(candidates.size() - chosen.size()); left != m_left) {
        m_left = left;
        emit changed();
    }
    struct Send {
        QString id, path, pic;
    };
    QList<Send> send;
    bool found = false;
    for (const QString& id : chosen) {
        QJsonObject entry = mine.value(id).toObject();
        if (!entry.value(str("in")).toString().isEmpty())
            continue;
        const QJsonObject had = account.value(Kept::skinField(id)).toObject();
        if (had.value(str("pic")) == entry.value(str("pic")) && !had.value(str("in")).toString().isEmpty()) {
            entry.insert(str("in"), had.value(str("in")));
            mine.insert(id, entry);
            found = true;
            continue;
        }
        send.append({ id, byId.value(id)->path, entry.value(str("pic")).toString() });
    }
    if (found) {
        all.insert(str("skins"), mine);
        setRecord(all);
        Together::kept(str("wardrobe"));
    }
    if (send.isEmpty() || !idle() || PortalAccount::Later::get()->pace() != PortalAccount::Later::Pace::Normal)
        return;
    const qint64 now = nowMs();
    if (now - noteOf("wardrobe:full").value(str("at")).toDouble() < PortalAccount::SavedPacks::kDay || now < noteOf("wardrobe:known").value(str("not")).toDouble())
        return;
    // The first upload of everybody with a wardrobe is spread over three days. An account that has one already waits for
    // nothing.
    if (account.isEmpty() && now < PortalAccount::SavedPacks::firstRound(Service::get()->id(), static_cast<qint64>(all.value(str("seen")).toDouble()), 3))
        return;
    m_sending = true;
    const QString who = Service::get()->id();
    // Pictures nobody can point to are no use to anybody, so a service that keeps no wardrobe yet gets none.
    if (!m_kept && !noteOf("wardrobe:known").value(str("yes")).toBool()) {
        Service::get()->call(this, "GET", str("/sync/wardrobe"), {}, [this, who](const Reply& reply) {
            m_sending = false;
            if (who != Service::get()->id())
                return;
            if (reply.ok || (reply.status == 404 && reply.error == QLatin1String("empty"))) {
                setNoteOf("wardrobe:known", { { str("yes"), true } });
                upload();
            } else if (reply.status == 404) {
                setNoteOf("wardrobe:known", { { str("not"), static_cast<double>(nowMs() + PortalAccount::SavedPacks::kDay) } });
            }
        });
        return;
    }
    struct Packed {
        QByteArray file;
        QStringList ids;
    };
    auto* watcher = new QFutureWatcher<Packed>(this);
    connect(watcher, &QFutureWatcher<Packed>::finished, this, [this, watcher, who] {
        watcher->deleteLater();
        const Packed packed = watcher->result();
        if (packed.ids.isEmpty() || who != Service::get()->id() || !on()) {
            m_sending = false;
            return;
        }
        put(packed.file, packed.ids);
    });
    watcher->setFuture(QtConcurrent::run([send] {
        QHash<QString, QByteArray> pictures;
        Packed out;
        qint64 size = 0;
        for (const Send& one : send) {
            const QByteArray png = plainPicture(one.path, one.pic);
            if (png.isEmpty() || png.size() > Kept::kBundleBytes)
                continue;
            if (size > 0 && size + png.size() > Kept::kBundleBytes)
                break;
            if (!pictures.contains(one.pic))
                size += png.size();
            pictures.insert(one.pic, png);
            out.ids.append(one.id);
        }
        // One or two that were just made go as they are; a bundle of them would be fetched whole for one of the two.
        if (pictures.size() == 1)
            out.file = pictures.cbegin().value();
        else if (!pictures.isEmpty())
            out.file = Kept::bundle(pictures);
        return out;
    }));
}

void WardrobeFollow::put(const QByteArray& file, const QStringList& ids)
{
    const QString who = Service::get()->id();
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(file, QCryptographicHash::Sha256).toHex());
    const QJsonObject before = record().value(str("skins")).toObject();
    Service::get()->send(this, "PUT", str("/files/") + hash, "application/octet-stream", file, [this, who, hash, ids, before](const Reply& reply) {
        m_sending = false;
        if (who != Service::get()->id())
            return;
        if (!reply.ok) {
            if (reply.status == 413) {
                setNoteOf("wardrobe:full", { { str("at"), static_cast<double>(nowMs()) } });
                emit changed();
            }
            return;  // the next look tries again
        }
        if (full()) {
            setNoteOf("wardrobe:full", {});
            emit changed();
        }
        QJsonObject all = record();
        QJsonObject mine = all.value(str("skins")).toObject();
        for (const QString& id : ids) {
            QJsonObject entry = mine.value(id).toObject();
            // Painted on, or deleted, while it was on its way.
            if (entry.isEmpty() || entry.value(str("pic")) != before.value(id).toObject().value(str("pic")))
                continue;
            entry.insert(str("in"), hash);
            mine.insert(id, entry);
        }
        all.insert(str("skins"), mine);
        setRecord(all);
        Together::kept(str("wardrobe"));
        QTimer::singleShot(3000, this, &WardrobeFollow::upload);
    });
}

}  // namespace Portal
