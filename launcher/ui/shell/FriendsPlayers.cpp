// SPDX-License-Identifier: GPL-3.0-only
#include "FriendsPlayers.h"

#include "KeptFile.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtConcurrent>

#include <algorithm>
#include <utility>

#include "Application.h"
#include "wardrobe/SkinHistory.h"
#include "wardrobe/SkinImports.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

using PortalSocial::PlayerLog;
using PortalSocial::PlayerRecord;

namespace {

// Between two questions to the session server. Mojang allows a few hundred a minute from one
// address; fifty friends at this pace take a quarter of a minute and stay far under that.
constexpr int GapMs = 250;
constexpr qint64 ProfileBytes = 256 * 1024;
constexpr qint64 TextureBytes = 1024 * 1024;
// A player whose answer could not be used is left alone this long.
constexpr qint64 FailedRestMs = 5 * 60 * 1000;
// After three tries with no answer at all, what is waiting is dropped until somebody asks again.
constexpr int OfflineTries = 3;

qint64 now()
{
    return QDateTime::currentMSecsSinceEpoch();
}

class LiveMojang : public MojangSource {
   public:
    void get(QObject* ctx, const QUrl& url, qint64 maxBytes, Done done) override
    {
        if (!APPLICATION || !APPLICATION->network()) {
            QTimer::singleShot(0, ctx, [done] { done(Reply()); });
            return;
        }
        QNetworkRequest request(url);
        request.setTransferTimeout(15000);
        QNetworkReply* reply = APPLICATION->network()->get(request);
        // Nothing Mojang sends here is ever this big; whatever is, is not read.
        QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply, maxBytes](qint64 got, qint64) {
            if (got > maxBytes) {
                reply->setProperty("tooBig", true);
                reply->abort();
            }
        });
        QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
        QObject::connect(reply, &QNetworkReply::finished, ctx, [reply, done] {
            Reply out;
            out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            out.tooBig = reply->property("tooBig").toBool();
            out.retryAfter = reply->rawHeader("Retry-After").trimmed().toInt();
            if (!out.tooBig)
                out.body = reply->readAll();
            done(out);
        });
    }
};

// What a downloaded picture turned out to be. Runs off the GUI thread.
struct Checked {
    QString key;
    bool ok = false;
    bool legacy = false;
    int scale = 1;
    int frames = 1;
};

Checked checkPicture(const QString& folder, const QByteArray& png, bool cape)
{
    Checked out;
    QImage image;
    if (!image.loadFromData(png, "PNG"))
        return out;
    if (cape) {
        const PortalSocial::CapeShape shape = PortalSocial::capeShape(image.size());
        if (!shape.ok)
            return out;
        out.scale = shape.scale;
        out.frames = shape.frames;
    } else {
        if (image.width() != 64 || (image.height() != 64 && image.height() != 32))
            return out;
        out.legacy = image.height() == 32;
    }
    out.key = Wardrobe::pictureDigest(png);
    if (out.key.isEmpty())
        return out;
    const QString path = QDir(folder).filePath(QStringLiteral("textures/") + out.key + QStringLiteral(".png"));
    if (!QFileInfo::exists(path)) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(png) != png.size() || !file.commit())
            return out;
    }
    out.ok = true;
    return out;
}

// One thing an older record said, found off the GUI thread and written into the log on it.
struct Sighting {
    enum Kind { Name, Skin, Together } kind = Name;
    QString uuid;
    QString name;
    QString how;
    QString instance;
    qint64 at = 0;
    PlayerLog::Look look;
};

QList<Sighting> findSeeds(const QString& folder, const QString& busts, const PlayerWatch::Seeds& seeds, QSet<QString> wanted)
{
    QList<Sighting> out;
    const qint64 at = now();
    for (const QVariantMap& line : seeds.recent) {
        const QString uuid = PortalSocial::plainUuid(line.value(QStringLiteral("uuid")).toString());
        const qint64 seen = line.value(QStringLiteral("lastSeen")).toLongLong();
        if (uuid.isEmpty() || seen <= 0 || seen > at)
            continue;
        wanted.insert(uuid);
        out.append({ Sighting::Name, uuid, line.value(QStringLiteral("name")).toString(), QStringLiteral("game"), {}, seen, {} });
        const QString instance = line.value(QStringLiteral("instance")).toString();
        if (!instance.isEmpty())
            out.append({ Sighting::Together, uuid, {}, {}, instance, seen, {} });
    }
    for (const QVariantMap& link : seeds.links) {
        const QString uuid = PortalSocial::plainUuid(link.value(QStringLiteral("uuid")).toString());
        if (uuid.isEmpty())
            continue;
        wanted.insert(uuid);
        const qint64 played = link.value(QStringLiteral("lastPlayed")).toLongLong();
        out.append({ Sighting::Name, uuid, link.value(QStringLiteral("name")).toString(), played > 0 ? QStringLiteral("game") : QStringLiteral("linked"), {},
                     played > 0 && played <= at ? played : 0, {} });
    }

    // Skins an older Portal fetched for the busts, dated by when it wrote them.
    const QFileInfoList kept = QDir(busts).entryInfoList({ QStringLiteral("player-*.png") }, QDir::Files);
    for (const QFileInfo& file : kept) {
        const QStringList parts = file.completeBaseName().split(QLatin1Char('-'));
        if (parts.size() != 3 || file.size() > TextureBytes)
            continue;
        const QString uuid = PortalSocial::plainUuid(parts.at(1));
        if (uuid.isEmpty())
            continue;
        QFile in(file.absoluteFilePath());
        if (!in.open(QIODevice::ReadOnly))
            continue;
        const Checked picture = checkPicture(folder, in.readAll(), false);
        if (!picture.ok)
            continue;
        wanted.insert(uuid);
        PlayerLog::Look look;
        look.key = picture.key;
        look.slim = parts.at(2) == QLatin1String("slim");
        look.legacy = picture.legacy;
        out.append({ Sighting::Skin, uuid, {}, QStringLiteral("cache"), {}, std::min(at, file.lastModified().toMSecsSinceEpoch()), look });
    }

    // A game that met them keeps their name for a month in its usercache.
    for (const QString& root : seeds.gameRoots) {
        const QFileInfo cache(QDir(root).filePath(QStringLiteral("usercache.json")));
        if (!cache.isFile() || cache.size() > 4 * 1024 * 1024)
            continue;
        QFile in(cache.absoluteFilePath());
        if (!in.open(QIODevice::ReadOnly))
            continue;
        for (const PortalSocial::CachedName& name : PortalSocial::parseUsercache(in.readAll())) {
            if (wanted.contains(name.uuid) && name.seenAt > 0 && name.seenAt <= at)
                out.append({ Sighting::Name, name.uuid, name.name, QStringLiteral("usercache"), {}, name.seenAt, {} });
        }
    }
    return out;
}

}  // namespace

void RecordedMojang::get(QObject* ctx, const QUrl& url, qint64 maxBytes, Done done)
{
    m_asked++;
    Reply reply;
    if (!m_offline && !m_folder.isEmpty()) {
        const QDir dir(m_folder);
        const QString last = url.path().section(QLatin1Char('/'), -1);
        QString file;
        int missing = 404;
        if (url.host() == QLatin1String("sessionserver.mojang.com")) {
            const QString plain = PortalSocial::plainUuid(last);
            if (m_limited || QFile::exists(dir.filePath(QStringLiteral("profiles/%1.429").arg(plain)))) {
                reply.status = 429;
                reply.retryAfter = 30;
            } else {
                file = dir.filePath(QStringLiteral("profiles/%1.json").arg(plain));
                missing = 204;
            }
        } else if (url.host() == QLatin1String("textures.minecraft.net")) {
            file = dir.filePath(QStringLiteral("textures/%1.png").arg(last));
        } else if (url.path().contains(QLatin1String("/lookup/name/"))) {
            file = dir.filePath(QStringLiteral("names/%1.json").arg(last.toLower()));
        }
        if (!file.isEmpty()) {
            QFile in(file);
            if (in.open(QIODevice::ReadOnly)) {
                reply.status = 200;
                reply.body = in.read(maxBytes + 1);
                reply.tooBig = reply.body.size() > maxBytes;
            } else {
                reply.status = missing;
            }
        }
    }
    QTimer::singleShot(40, ctx, [done, reply] { done(reply); });
}

// ---------------------------------------------------------------------------

PlayerWatch* PlayerWatch::instance()
{
    static PlayerWatch* watch = new PlayerWatch(QCoreApplication::instance());
    return watch;
}

PlayerWatch::PlayerWatch(QObject* parent) : QObject(parent)
{
    m_folder = APPLICATION ? QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("friends")) : QString();
    m_log = PlayerLog(m_folder);
    m_writer.setMaxThreadCount(1);
    m_source = std::make_unique<LiveMojang>();
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run never asks Mojang about made-up players: nothing answers until a run brings its replies.
    if (UiDriver::requested())
        m_source = std::make_unique<RecordedMojang>();
#endif

    m_gap.setSingleShot(true);
    m_gap.setInterval(GapMs);
    connect(&m_gap, &QTimer::timeout, this, &PlayerWatch::pump);
    m_resume.setSingleShot(true);
    connect(&m_resume, &QTimer::timeout, this, [this] {
        m_pausedUntil = 0;
        m_pauseKind.clear();
        emit stateChanged();
        pump();
    });
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1500);
    connect(&m_saveTimer, &QTimer::timeout, this, &PlayerWatch::writeNow);
    if (QCoreApplication::instance())
        connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, &PlayerWatch::flush);

    readLog(0);
}

void PlayerWatch::readLog(int tries)
{
    const QString folder = m_folder;
    (void)QtConcurrent::run([folder] {
        PlayerLog log(folder);
        const PlayerLog::Loaded how = log.load();
        // Pictures nothing points at any more are cleared away; only from a record that was read whole.
        if (how == PlayerLog::Loaded::Read) {
            const QSet<QString> keep = log.textureKeys();
            const QDir textures(QDir(folder).filePath(QStringLiteral("textures")));
            for (const QFileInfo& file : textures.entryInfoList({ QStringLiteral("*.png") }, QDir::Files)) {
                if (!keep.contains(file.completeBaseName()))
                    QFile::remove(file.absoluteFilePath());
            }
        }
        return std::make_pair(log, how);
    }).then(this, [this, tries](const std::pair<PlayerLog, PlayerLog::Loaded>& result) {
        // Another program has it. What was seen before is worth half a minute of waiting; after that this run only looks.
        if (result.second == PlayerLog::Loaded::Busy && tries < 6)
            QTimer::singleShot(5000, this, [this, tries] { readLog(tries + 1); });
        else
            loaded(result.first, result.second);
    });
}

PlayerWatch::~PlayerWatch()
{
    m_writer.waitForDone(3000);
}

void PlayerWatch::loaded(const PlayerLog& log, PlayerLog::Loaded how)
{
    m_log = log;
    m_ready = true;
    m_setAside = log.setAsidePath();
    m_logState = how == PlayerLog::Loaded::SetAside ? QStringLiteral("setAside") : how == PlayerLog::Loaded::Newer ? QStringLiteral("newer") : QStringLiteral("ready");
    const QList<std::function<void()>> early = std::exchange(m_early, {});
    for (const auto& run : early)
        run();
    runSeeds();
    emit stateChanged();
    emit changed(QString());
    pump();
}

void PlayerWatch::setSource(MojangSource* source)
{
    m_source.reset(source);
    m_queue.clear();
    m_soon.clear();
    m_status.clear();
    m_missing.clear();
    m_failedAt.clear();
    m_askedAt.clear();
    m_pausedUntil = 0;
    m_pauseKind.clear();
    m_offlineStreak = 0;
    m_limitStreak = 0;
    m_resume.stop();
    emit stateChanged();
    emit changed(QString());
}

const PlayerRecord* PlayerWatch::record(const QString& uuid) const
{
    return m_ready ? m_log.find(uuid) : nullptr;
}

QString PlayerWatch::nameOf(const QString& uuid) const
{
    const PlayerRecord* r = record(uuid);
    return r ? r->currentName() : QString();
}

QString PlayerWatch::texturePath(const QString& key) const
{
    return m_log.texturePath(key);
}

QString PlayerWatch::status(const QString& uuid) const
{
    return m_status.value(PortalSocial::plainUuid(uuid), QStringLiteral("idle"));
}

qint64 PlayerWatch::retryAt() const
{
    return m_pausedUntil > now() ? m_pausedUntil : 0;
}

void PlayerWatch::setStatus(const QString& plain, const QString& status)
{
    if (m_status.value(plain, QStringLiteral("idle")) == status)
        return;
    m_status.insert(plain, status);
    emit changed(plain);
}

// ---------------------------------------------------------------------------
// Asking

void PlayerWatch::want(const QStringList& uuids, qint64 maxAgeMs, bool soon)
{
    const qint64 at = now();
    QStringList added;
    for (const QString& uuid : uuids) {
        const QString plain = PortalSocial::plainUuid(uuid);
        if (plain.isEmpty() || m_missing.contains(plain) || at - m_failedAt.value(plain, -FailedRestMs) < FailedRestMs)
            continue;
        if (!m_ready) {
            m_early.append([this, plain, maxAgeMs, soon] { want({ plain }, maxAgeMs, soon); });
            continue;
        }
        const PlayerRecord* known = m_log.find(plain);
        // An answer that changed nothing is not written down, so this run's own answers count too. A question nobody
        // answered does not.
        const qint64 last = std::max(known ? known->checked : 0, m_askedAt.value(plain));
        if (last > 0 && at - last < maxAgeMs && at >= last)
            continue;
        if (plain == m_asking)
            continue;
        if (m_queue.contains(plain)) {
            if (soon && !m_soon.contains(plain)) {
                m_queue.removeAll(plain);
                m_queue.prepend(plain);
                m_soon.insert(plain);
            }
            continue;
        }
        if (soon) {
            m_queue.prepend(plain);
            m_soon.insert(plain);
        } else {
            m_queue.append(plain);
        }
        // Waiting behind a pause says why it waits.
        m_status.insert(plain, m_pausedUntil > at && !m_pauseKind.isEmpty() ? m_pauseKind : QStringLiteral("queued"));
        added.append(plain);
    }
    // Never from inside the caller: a binding that asks must not hear back while it is still being worked out.
    if (!added.isEmpty()) {
        QMetaObject::invokeMethod(
            this,
            [this, added] {
                for (const QString& plain : added)
                    emit changed(plain);
                pump();
            },
            Qt::QueuedConnection);
    }
}

void PlayerWatch::retry(const QString& uuid)
{
    const QString plain = PortalSocial::plainUuid(uuid);
    if (plain.isEmpty())
        return;
    m_failedAt.remove(plain);
    m_askedAt.remove(plain);
    // A pause for having no answer gives way to somebody asking; one Mojang asked for does not.
    if (m_offlineStreak > 0 && m_limitStreak == 0) {
        m_offlineStreak = 0;
        m_pausedUntil = 0;
        m_pauseKind.clear();
        m_resume.stop();
        emit stateChanged();
    }
    want({ plain }, 0, true);
}

void PlayerWatch::pump()
{
    if (!m_ready || !m_asking.isEmpty() || m_queue.isEmpty() || m_gap.isActive())
        return;
    const qint64 at = now();
    if (m_pausedUntil > at) {
        if (!m_resume.isActive())
            m_resume.start(static_cast<int>(std::min<qint64>(m_pausedUntil - at, 15 * 60 * 1000)));
        return;
    }
    const QString plain = m_queue.takeFirst();
    m_soon.remove(plain);
    ask(plain);
}

void PlayerWatch::ask(const QString& plain)
{
    m_asking = plain;
    setStatus(plain, QStringLiteral("asking"));
    m_source->get(this, QUrl(QStringLiteral("https://sessionserver.mojang.com/session/minecraft/profile/%1?unsigned=false").arg(plain)), ProfileBytes,
                  [this, plain](const MojangSource::Reply& reply) { answered(plain, reply); });
}

void PlayerWatch::pause(qint64 until)
{
    m_pausedUntil = until;
    m_resume.start(static_cast<int>(std::max<qint64>(0, until - now())));
    emit stateChanged();
}

void PlayerWatch::answered(const QString& plain, const MojangSource::Reply& reply)
{
    const qint64 at = now();
    const auto next = [this] {
        m_asking.clear();
        m_gap.start();
    };

    if (reply.status == 429) {
        // Slow down: everything waits, this one first in line again.
        m_asking.clear();
        m_limitStreak++;
        const qint64 wait = reply.retryAfter > 0 ? qint64(reply.retryAfter) * 1000 : std::min<qint64>(30000LL << std::min(m_limitStreak - 1, 5), 10 * 60 * 1000);
        m_queue.prepend(plain);
        m_pauseKind = QStringLiteral("limited");
        for (const QString& waiting : std::as_const(m_queue))
            setStatus(waiting, QStringLiteral("limited"));
        pause(at + wait);
        return;
    }
    m_limitStreak = 0;

    if (reply.status == 0) {
        // Nothing answered: the network is down, or Mojang is.
        m_asking.clear();
        m_offlineStreak++;
        m_pauseKind = QStringLiteral("offline");
        setStatus(plain, QStringLiteral("offline"));
        if (m_offlineStreak >= OfflineTries) {
            for (const QString& waiting : std::as_const(m_queue))
                setStatus(waiting, QStringLiteral("offline"));
            m_queue.clear();
            m_soon.clear();
            m_pausedUntil = at + 5 * 60 * 1000;
            emit stateChanged();
            return;
        }
        m_queue.prepend(plain);
        for (const QString& waiting : std::as_const(m_queue))
            setStatus(waiting, QStringLiteral("offline"));
        pause(at + std::min<qint64>(15000LL << (m_offlineStreak - 1), 5 * 60 * 1000));
        return;
    }
    m_offlineStreak = 0;

    if (reply.status == 204 || reply.status == 404) {
        // No such player any more: a deleted account, or a UUID that never was one.
        m_missing.insert(plain);
        m_log.sawChecked(plain, at, true);
        if (m_log.isDirty())
            scheduleSave();
        setStatus(plain, QStringLiteral("missing"));
        next();
        return;
    }
    const PortalSocial::MojangProfile profile = reply.status == 200 && !reply.tooBig ? PortalSocial::parseMojangProfile(reply.body) : PortalSocial::MojangProfile();
    if (!profile.ok || profile.id != plain) {
        m_failedAt.insert(plain, at);
        setStatus(plain, QStringLiteral("failed"));
        next();
        return;
    }

    if (!profile.signature.isEmpty())
        emit signedProfile(plain, profile.value, profile.signature);

    const QString skinUrl = profile.skinUrl.isEmpty() ? PortalSocial::defaultSkinUrl(profile.slim) : profile.skinUrl;
    fetchTexture(skinUrl, false, [this, plain, profile, skinUrl](const Picture& skin) {
        if (profile.capeUrl.isEmpty()) {
            finish(plain, profile, skin, skinUrl, Picture(), QString());
            return;
        }
        fetchTexture(profile.capeUrl, true, [this, plain, profile, skin, skinUrl](const Picture& cape) { finish(plain, profile, skin, skinUrl, cape, profile.capeUrl); });
    });
}

QString PlayerWatch::knownTexture(const QString& textureHash) const
{
    if (textureHash.isEmpty())
        return {};
    for (const QString& uuid : m_log.uuids()) {
        const PlayerRecord* r = m_log.find(uuid);
        for (const auto& s : r->skins) {
            if (s.texture == textureHash && QFileInfo::exists(m_log.texturePath(s.key)))
                return s.key;
        }
        for (const auto& c : r->capes) {
            if (c.texture == textureHash && QFileInfo::exists(m_log.texturePath(c.key)))
                return c.key;
        }
    }
    return {};
}

void PlayerWatch::wantCape(const QString& textureHash, QObject* ctx, std::function<void(const QString& file)> done)
{
    wantTexture(textureHash, true, ctx, done);
}

void PlayerWatch::wantSkin(const QString& textureHash, QObject* ctx, std::function<void(const QString& file)> done)
{
    wantTexture(textureHash, false, ctx, done);
}

void PlayerWatch::wantTexture(const QString& textureHash, bool cape, QObject* ctx, std::function<void(const QString& file)> done)
{
    static const QRegularExpression hash(QStringLiteral("^[0-9a-f]{16,64}$"));
    if (!hash.match(textureHash).hasMatch())
        return;
    if (!m_ready) {
        m_early.append([this, textureHash, cape, ctx = QPointer<QObject>(ctx), done] {
            if (ctx)
                wantTexture(textureHash, cape, ctx, done);
        });
        return;
    }
    fetchTexture(QStringLiteral("https://textures.minecraft.net/texture/") + textureHash, cape, [this, ctx = QPointer<QObject>(ctx), done](const Picture& picture) {
        if (ctx)
            done(picture.ok ? texturePath(picture.key) : QString());
    });
}

void PlayerWatch::fetchTexture(const QString& url, bool cape, std::function<void(const Picture&)> done)
{
    // A picture Portal already has is never fetched twice: the texture host names them by what they are.
    const QString hash = Wardrobe::textureHashOf(url);
    const QString known = knownTexture(hash);
    if (!known.isEmpty()) {
        Picture picture;
        picture.key = known;
        picture.ok = true;
        for (const QString& uuid : m_log.uuids()) {
            const PlayerRecord* r = m_log.find(uuid);
            if (const auto* s = r->skin(known))
                picture.legacy = s->legacy;
            if (const auto* c = r->capeEntry(known)) {
                picture.scale = c->scale;
                picture.frames = c->frames;
            }
        }
        done(picture);
        return;
    }
    const QString folder = m_folder;
    m_source->get(this, QUrl(url), TextureBytes, [this, folder, cape, done](const MojangSource::Reply& reply) {
        if (reply.status != 200 || reply.tooBig) {
            done(Picture());
            return;
        }
        const QByteArray body = reply.body;
        (void)QtConcurrent::run([folder, body, cape] { return checkPicture(folder, body, cape); }).then(this, [done](const Checked& checked) {
            Picture picture;
            picture.key = checked.key;
            picture.ok = checked.ok;
            picture.legacy = checked.legacy;
            picture.scale = checked.scale;
            picture.frames = checked.frames;
            done(picture);
        });
    });
}

void PlayerWatch::finish(const QString& plain, const PortalSocial::MojangProfile& profile, const Picture& skin, const QString& skinUrl, const Picture& cape,
                         const QString& capeUrl)
{
    const qint64 at = now();
    PlayerLog::Look look;
    look.key = skin.key;
    look.texture = Wardrobe::textureHashOf(skinUrl);
    look.slim = profile.slim;
    look.legacy = skin.legacy;
    look.fallback = profile.skinUrl.isEmpty();
    if (skin.ok && (capeUrl.isEmpty() || cape.ok)) {
        PlayerLog::Back back;
        if (!capeUrl.isEmpty()) {
            back.key = cape.key;
            back.texture = Wardrobe::textureHashOf(capeUrl);
            back.scale = cape.scale;
            back.frames = cape.frames;
        }
        m_log.sawProfile(plain, profile.name, look, back, at);
        m_askedAt.insert(plain, at);
        m_status.insert(plain, QStringLiteral("idle"));
    } else {
        // The name is in; a picture that did not come is asked for again later. So this does not count as an answer:
        // the rest after a failure is minutes, the one after an answer is hours or days.
        m_log.sawName(plain, profile.name, at, QStringLiteral("mojang"));
        if (skin.ok)
            m_log.sawSkin(plain, look, at, QStringLiteral("mojang"));
        m_failedAt.insert(plain, at);
        m_status.insert(plain, QStringLiteral("failed"));
    }
    if (m_log.isDirty())
        scheduleSave();
    emit changed(plain);
    m_asking.clear();
    m_gap.start();
}

// ---------------------------------------------------------------------------
// What the game and the links say

void PlayerWatch::sawInGame(const QString& uuid, const QString& name, const QString& instance)
{
    if (!m_ready) {
        m_early.append([this, uuid, name, instance] { sawInGame(uuid, name, instance); });
        return;
    }
    const qint64 at = now();
    bool worth = m_log.sawName(uuid, name, at, QStringLiteral("game"));
    worth = m_log.sawTogether(uuid, instance, at) || worth;
    if (worth) {
        scheduleSave();
        emit changed(PortalSocial::plainUuid(uuid));
    }
}

void PlayerWatch::sawLink(const QString& uuid, const QString& name)
{
    if (!m_ready) {
        m_early.append([this, uuid, name] { sawLink(uuid, name); });
        return;
    }
    if (m_log.sawName(uuid, name, 0, QStringLiteral("linked"))) {
        scheduleSave();
        emit changed(PortalSocial::plainUuid(uuid));
    }
}

void PlayerWatch::seed(const Seeds& seeds)
{
    if (m_hasSeeds)
        return;
    m_seeds = seeds;
    m_hasSeeds = true;
    if (m_ready)
        runSeeds();
}

void PlayerWatch::runSeeds()
{
    if (!m_hasSeeds || m_seeding || m_log.seeded() || m_log.readOnly() || !APPLICATION)
        return;
    m_seeding = true;
    const QString folder = m_folder;
    const QString busts = QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("cache/busts"));
    const Seeds seeds = m_seeds;
    const QStringList known = m_log.uuids();
    const QSet<QString> wanted(known.begin(), known.end());
    (void)QtConcurrent::run([folder, busts, seeds, wanted] { return findSeeds(folder, busts, seeds, wanted); }).then(this, [this](const QList<Sighting>& found) {
        m_seeding = false;
        for (const Sighting& s : found) {
            switch (s.kind) {
                case Sighting::Name:
                    m_log.sawName(s.uuid, s.name, s.at, s.how);
                    break;
                case Sighting::Skin:
                    m_log.sawSkin(s.uuid, s.look, s.at, s.how);
                    break;
                case Sighting::Together:
                    m_log.sawTogether(s.uuid, s.instance, s.at);
                    break;
            }
        }
        m_log.markSeeded();
        scheduleSave();
        emit changed(QString());
    });
}

void PlayerWatch::lookupName(const QString& name, QObject* ctx, std::function<void(const QString&, const QString&, int)> done)
{
    m_source->get(ctx, QUrl(QStringLiteral("https://api.minecraftservices.com/minecraft/profile/lookup/name/") + name), 64 * 1024,
                  [done](const MojangSource::Reply& reply) {
                      const QJsonObject found = QJsonDocument::fromJson(reply.body).object();
                      const QString uuid = PortalSocial::plainUuid(found.value(QStringLiteral("id")).toString());
                      const QString proper = found.value(QStringLiteral("name")).toString();
                      if (reply.status != 200 || uuid.isEmpty() || proper.isEmpty())
                          done({}, {}, reply.status);
                      else
                          done(uuid, proper, reply.status);
                  });
}

// ---------------------------------------------------------------------------
// Writing

void PlayerWatch::scheduleSave()
{
    if (!m_log.readOnly())
        m_saveTimer.start();
}

void PlayerWatch::writeNow()
{
    if (m_log.readOnly() || !m_log.isDirty() || m_folder.isEmpty())
        return;
    const QByteArray data = m_log.serialize();
    const QString path = m_log.filePath();
    m_log.markSaved();
    (void)QtConcurrent::run(&m_writer, [path, data] {
        QDir().mkpath(QFileInfo(path).absolutePath());
        return KeptFile::save(path, data).isEmpty();
    }).then(this, [this](bool ok) {
        if (ok) {
            m_failedWrites = 0;
            if (m_logState == QLatin1String("unwritable")) {
                m_logState = QStringLiteral("ready");
                emit stateChanged();
            }
            return;
        }
        m_log.markDirty();
        m_failedWrites++;
        if (m_logState != QLatin1String("unwritable")) {
            m_logState = QStringLiteral("unwritable");
            emit stateChanged();
        }
        // A few more tries, further apart; then it waits for the next change.
        if (m_failedWrites < 4)
            m_saveTimer.start(10000 * m_failedWrites);
    });
}

void PlayerWatch::flush()
{
    m_saveTimer.stop();
    m_writer.waitForDone(3000);
    if (m_ready && !m_log.readOnly() && m_log.isDirty() && !m_folder.isEmpty())
        m_log.save();
}

}  // namespace Portal
