// SPDX-License-Identifier: GPL-3.0-only
#include "WardrobeKept.h"

#include <QCryptographicHash>
#include <QJsonDocument>

#include <algorithm>

#include "SkinImports.h"

namespace Wardrobe::OnAccount {

namespace {

const QLatin1String kSkin("skin:");
const QLatin1String kOutfit("outfit:");
constexpr int kBundleFormat = 1;

QString short24(const QString& text)
{
    return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
}

QString firstFree(const QString& wanted, const std::function<bool(const QString&)>& taken)
{
    QString id = wanted;
    for (int n = 2; taken(id); ++n)
        id = short24(wanted + QLatin1Char('#') + QString::number(n));
    return id;
}

}  // namespace

QString skinField(const QString& id)
{
    return kSkin + id;
}

QString outfitField(const QString& id)
{
    return kOutfit + id;
}

QString skinOf(const QString& field)
{
    return field.startsWith(kSkin) ? field.mid(kSkin.size()) : QString();
}

QString outfitOf(const QString& field)
{
    return field.startsWith(kOutfit) ? field.mid(kOutfit.size()) : QString();
}

QString freshSkinId(const QString& pic, const QString& name, const std::function<bool(const QString&)>& taken)
{
    const QString plain = pic.left(24);
    return taken(plain) ? firstFree(short24(pic + QLatin1Char('\n') + name.toLower()), taken) : plain;
}

QString freshOutfitId(const QString& skinId, const QString& name, const std::function<bool(const QString&)>& taken)
{
    return firstFree(short24(QStringLiteral("outfit\n") + skinId + QLatin1Char('\n') + name.toLower()), taken);
}

QJsonObject gone()
{
    return { { QStringLiteral("gone"), true } };
}

bool isGone(const QJsonValue& value)
{
    return value.toObject().value(QStringLiteral("gone")).toBool();
}

bool readable(const QJsonValue& value)
{
    const QJsonObject one = value.toObject();
    return isGone(value) || (!one.value(QStringLiteral("name")).toString().isEmpty() && (one.contains(QStringLiteral("pic")) || one.contains(QStringLiteral("skin"))));
}

QStringList chosen(QList<Skin> skins, int most)
{
    std::stable_sort(skins.begin(), skins.end(), [](const Skin& a, const Skin& b) { return a.added > b.added; });
    QStringList out;
    int newest = 0;
    for (const Skin& one : std::as_const(skins)) {
        if (one.favourite || newest < most)
            out.append(one.id);
        ++newest;
    }
    return out;
}

QByteArray bundle(const QHash<QString, QByteArray>& pictures)
{
    QJsonObject all;
    for (auto it = pictures.cbegin(); it != pictures.cend(); ++it)
        all.insert(it.key(), QString::fromLatin1(it.value().toBase64()));
    return QJsonDocument(QJsonObject{ { QStringLiteral("format"), kBundleFormat }, { QStringLiteral("pictures"), all } }).toJson(QJsonDocument::Compact);
}

QByteArray pictureIn(const QByteArray& file, const QString& pic)
{
    QByteArray png = file;
    if (!file.startsWith("\x89PNG")) {
        const QJsonObject root = QJsonDocument::fromJson(file).object();
        if (root.value(QStringLiteral("format")).toInt() != kBundleFormat)
            return {};
        png = QByteArray::fromBase64(root.value(QStringLiteral("pictures")).toObject().value(pic).toString().toLatin1());
    }
    return !png.isEmpty() && pictureDigest(png) == pic ? png : QByteArray();
}

}  // namespace Wardrobe::OnAccount
