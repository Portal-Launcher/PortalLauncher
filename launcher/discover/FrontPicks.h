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

// Every collection of this kind that is out in any week, whether or not it has this one: the document's own, then the
// launcher's that it does not replace. None of those for a holiday.
QList<Collection> standingCollections(const QString& type, const QJsonObject& document, const QDate& day);

// One of the launcher's own by its ID, with its kind; without an ID when there is none.
Collection ownCollection(const QString& id);

// Whether the document says anything of its own about this one, which is how one of the launcher's is changed or taken down.
bool names(const QJsonObject& document, const QString& id);

// Another picture of this project to stand for it in a collection, where the one its maker put forward is of a menu or of
// a page of text. Empty for nearly all of them.
QString pictureOf(const QString& key);

// What is known of a collection beside its words.
struct Facts {
    // The Minecraft version and loader ("neoforge") an instance for all of it is made with. No loader when none of it needs one.
    QString game;
    QString loader;
    // One of these is used at a time, as with shaders.
    bool single = false;
    // So many of the first are different ways to do the same thing, and one of them is enough: all of them with `single`.
    int oneOf = 0;
    // Data packs that are meant for a new world.
    bool newWorld = false;
    // Where in its cover the subject stands, 0 at the left edge and 1 at the right.
    double focus = 0.5;
};
// `hits` are the projects in it as Discover knows them. Portal's own mods were tried with one version; for anybody else's
// it is the version and loader most of them are there for.
Facts factsOf(const Collection& one, const QList<QVariantMap>& hits);

// Whether somebody who types this looks for this collection: each word begins a word of its title or its text, and at
// least one of them a word of its title.
bool answers(const Collection& one, const QString& typed);

}  // namespace Discovery::Front
