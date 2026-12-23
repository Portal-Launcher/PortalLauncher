// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

// The wardrobe as the account keeps it: a field for each skin and each outfit, and the pictures in small files beside it.
// Only the shape of it; WardrobeFollow does the work.
namespace Wardrobe::OnAccount {

// Of more than this the newest go along, and every favourite.
inline constexpr int kMostSkins = 500;
// The document stays far below the 512 KB the service takes, however many favourites there are.
inline constexpr int kMostFields = 900;
// Pictures of a first upload travel together, so many bytes of them in one file at most.
inline constexpr qint64 kBundleBytes = 600 * 1024;

QString skinField(const QString& id);
QString outfitField(const QString& id);
// The id in a field of that kind, empty for another kind.
QString skinOf(const QString& field);
QString outfitOf(const QString& field);

// The id of a skin when it is first seen: from its picture, so that two PCs which had the same skin before call it the
// same. A copy of a skin that is here as well gets one from its name too.
QString freshSkinId(const QString& pic, const QString& name, const std::function<bool(const QString&)>& taken);
// The same for an outfit: from the skin and the name.
QString freshOutfitId(const QString& skinId, const QString& name, const std::function<bool(const QString&)>& taken);

QJsonObject gone();
bool isGone(const QJsonValue& value);
// Whether this Portal can read that field: a newer one may keep skins in another way.
bool readable(const QJsonValue& value);

struct Skin {
    QString id;
    bool favourite = false;
    qint64 added = 0;
};
// Which go to the account.
QStringList chosen(QList<Skin> skins, int most = kMostSkins);

QByteArray bundle(const QHash<QString, QByteArray>& pictures);
// The picture in what was fetched, which is that picture alone or a bundle. Empty when it is not in there.
QByteArray pictureIn(const QByteArray& file, const QString& pic);

}  // namespace Wardrobe::OnAccount
