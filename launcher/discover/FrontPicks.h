// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDate>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// What somebody chose by hand for Discover's front page: the lead, the collections and a creator.
// All of it comes with the service's daily document: which collections have their week, and who made them. A few are part
// of the launcher, so there are some before the service has answered once.
namespace Discovery::Front {

struct Pick {
    QString key;   // the project, as Discover names it
    QString line;  // why, in the picker's words; empty when they gave none
    QString kind;  // what it is ("mod"); empty for the kind of the page it is on
};

struct Collection {
    QString id;
    QString title;
    QString text;
    QString by;    // who made it, by name
    QString byId;  // their Portal account; empty for Portal's own
    QString kind;  // the page it belongs to; empty for the one it is on
    // One picture that stands for all of it, out of the gallery of something in it; empty when nobody chose one.
    QString cover;
    QList<Pick> items;
    bool byStaff = false;  // made by Portal staff, whom nobody reports
};

struct Picks {
    QList<Pick> lead;
    QList<Collection> collections;
    // What a special week is called and is about, in the words of whoever planned it; empty in any other week.
    QString weekTitle;
    QString weekText;
    bool weekly = false;  // the collections are this week's, and others come after it
    QStringList makerKeys;  // three projects of the creator put forward
    QVariantMap maker;      // { key, name, about, face }

    // Every project named, once, by what kind of thing it is. `type` is the page's own.
    QHash<QString, QStringList> keys(const QString& type) const;
};

// The document's picks for this kind that are out on this day. The collections are those that have their week, with the
// highlighted one first whatever kind it is. From a service that knows no weeks: its own, then the launcher's that it
// does not replace (same id), those starting from another one each day. `service` is where the covers it keeps are.
Picks picksFor(const QString& type, const QJsonObject& document, const QDate& day, const QString& service = {});

// One collection as the service gives it. Without a `by` it is Portal's own, and comes in the reader's language.
Collection collectionFrom(const QJsonObject& object, const QString& service);

// The collections that are part of the launcher.
QList<Collection> ownCollections(const QString& type);

}  // namespace Discovery::Front
