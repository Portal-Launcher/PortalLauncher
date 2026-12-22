// SPDX-License-Identifier: GPL-3.0-only
#include "FriendsBusts.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include "Application.h"
#include "FriendsPlayers.h"
#include "minecraft/auth/AccountList.h"

namespace Portal {

namespace {

// Long enough that a list of friends costs nothing on most days, short enough that a new skin shows up.
constexpr qint64 KeepSeconds = 3 * 24 * 3600;

QVariantMap describe(const QString& path, bool slim)
{
    return QVariantMap{ { QStringLiteral("file"), QUrl::fromLocalFile(path) }, { QStringLiteral("slim"), slim } };
}

bool writeFile(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(data);
    return file.commit();
}

// A skin is 64 by 64, or 64 by 32 for the old ones. Anything else is not drawn.
bool looksLikeSkin(const QByteArray& data)
{
    QImage image;
    if (!image.loadFromData(data, "PNG"))
        return false;
    return image.width() == 64 && (image.height() == 64 || image.height() == 32);
}

}  // namespace

Busts* Busts::instance()
{
    static Busts* busts = new Busts(QCoreApplication::instance());
    return busts;
}

Busts::Busts(QObject* parent) : QObject(parent)
{
    // A skin changed in the wardrobe or a sign in brought one: the account busts follow.
    if (APPLICATION && APPLICATION->accounts()) {
        connect(APPLICATION->accounts(), &AccountList::listChanged, this, &Busts::bump);
        connect(APPLICATION->accounts(), &QAbstractItemModel::dataChanged, this, &Busts::bump);
    }
    // A player's skin came in, or changed since: their figures follow. Only for someone whose
    // skin moved, not for every answer that said nothing new.
    connect(PlayerWatch::instance(), &PlayerWatch::changed, this, [this](const QString& uuid) {
        const PortalSocial::PlayerRecord* known = uuid.isEmpty() ? nullptr : PlayerWatch::instance()->record(uuid);
        const QString wearing = known ? known->wearing : QString();
        if (!uuid.isEmpty() && m_wearing.value(uuid) == wearing)
            return;
        if (!uuid.isEmpty())
            m_wearing.insert(uuid, wearing);
        bump();
    });
}

void Busts::bump()
{
    m_revision++;
    emit changed();
}

QString Busts::folder() const
{
    return QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("cache/busts"));
}

QString Busts::plainUuid(const QString& uuid)
{
    QString plain = uuid.trimmed().toLower();
    plain.remove(QLatin1Char('-'));
    plain.remove(QLatin1Char('{'));
    plain.remove(QLatin1Char('}'));
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{32}$"));
    return hex.match(plain).hasMatch() ? plain : QString();
}

bool Busts::stale(const QDateTime& written, const QDateTime& now)
{
    return !written.isValid() || written.secsTo(now) > KeepSeconds || written.secsTo(now) < -3600;
}

Busts::Textures Busts::parseProfile(const QByteArray& json)
{
    Textures out;
    const QJsonArray properties = QJsonDocument::fromJson(json).object().value(QStringLiteral("properties")).toArray();
    for (const QJsonValue& value : properties) {
        const QJsonObject property = value.toObject();
        if (property.value(QStringLiteral("name")).toString() != QLatin1String("textures"))
            continue;
        const QByteArray decoded = QByteArray::fromBase64(property.value(QStringLiteral("value")).toString().toLatin1());
        const QJsonObject skin = QJsonDocument::fromJson(decoded).object().value(QStringLiteral("textures")).toObject().value(QStringLiteral("SKIN")).toObject();
        QUrl url(skin.value(QStringLiteral("url")).toString());
        // Only Mojang's own texture host; the profile service has never pointed anywhere else.
        if (!url.isValid() || !url.host().endsWith(QLatin1String("minecraft.net")))
            return out;
        url.setScheme(QStringLiteral("https"));
        out.url = url.toString();
        out.slim = skin.value(QStringLiteral("metadata")).toObject().value(QStringLiteral("model")).toString() == QLatin1String("slim");
        out.ok = true;
        return out;
    }
    return out;
}

QVariantMap Busts::account(const QString& profileId)
{
    if (profileId.isEmpty() || !APPLICATION || !APPLICATION->accounts())
        return {};
    AccountList* list = APPLICATION->accounts();
    // Written with dashes or without: both are the same player.
    const int row = list->findAccountByProfileId(plainUuid(profileId));
    if (row < 0)
        return {};
    const auto& skin = list->at(row)->accountData()->minecraftProfile.skin;
    if (skin.data.isEmpty())
        return {};
    // Named for what the skin looks like, so a changed skin is a new file and a new picture.
    const QString name = QString::fromLatin1(QCryptographicHash::hash(skin.data, QCryptographicHash::Sha1).toHex().left(20));
    const QString path = QDir(folder()).filePath(QStringLiteral("account-%1.png").arg(name));
    if (!QFileInfo::exists(path) && (!looksLikeSkin(skin.data) || !writeFile(path, skin.data)))
        return {};
    return describe(path, skin.variant.compare(QLatin1String("slim"), Qt::CaseInsensitive) == 0);
}

QVariantMap Busts::player(const QString& uuid)
{
    const QString plain = plainUuid(uuid);
    if (plain.isEmpty())
        return {};
    PlayerWatch* watch = PlayerWatch::instance();
    // Asks only when what is known is older than a few days, and through the one queue every
    // figure and profile shares, so a page of fifty faces is fifty paced questions at most.
    watch->want({ plain }, KeepSeconds * 1000);

    if (const PortalSocial::PlayerRecord* known = watch->record(plain)) {
        if (const PortalSocial::SkinSeen* skin = known->skin(known->wearing))
            return describe(watch->texturePath(skin->key), skin->slim);
    }
    // What an older Portal kept, until the record has a skin of its own for them.
    if (const auto kept = m_players.constFind(plain); kept != m_players.constEnd())
        return kept.value();
    for (const bool slim : { false, true }) {
        const QFileInfo kept(QDir(folder()).filePath(QStringLiteral("player-%1-%2.png").arg(plain, slim ? QStringLiteral("slim") : QStringLiteral("wide"))));
        if (!kept.exists())
            continue;
        const QVariantMap found = describe(kept.absoluteFilePath(), slim);
        m_players.insert(plain, found);
        return found;
    }
    return {};
}

}  // namespace Portal
