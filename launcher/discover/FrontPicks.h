// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDate>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// What somebody chose by hand for Discover's front page: the lead, the collections and a creator.
// The owner's own choices come with the service's daily document. A few collections are part of
// the launcher, so there are some on a day the service has none or cannot be reached.
namespace Discovery::Front {

struct Pick {
    QString key;   // the project, as Discover names it
    QString line;  // why, in the picker's words; empty when they gave none
};

struct Collection {
    QString id;
    QString title;
    QString text;
    QString by;
    // One picture that stands for all of it, out of the gallery of something in it; empty when nobody chose one.
    QString cover;
    QList<Pick> items;
};

struct Picks {
    QList<Pick> lead;
    QList<Collection> collections;
    QStringList makerKeys;  // three projects of the creator put forward
    QVariantMap maker;      // { key, name, about, face }

    // Every project named, once.
    QStringList keys() const;
};

// The document's picks for this kind that are out on this day, then the launcher's own collections
// it does not replace (same id), those starting from another one each day.
Picks picksFor(const QString& type, const QJsonObject& document, const QDate& day);

// The collections that are part of the launcher.
QList<Collection> ownCollections(const QString& type);

}  // namespace Discovery::Front
