// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>

// The settings the new window keeps in a table instead of writing a property
// for each: which stored value a row stands for, what kind of control it is,
// and whether it is an everyday setting or an advanced one.
//
// The rule for the level: something a player who has never read a modding
// guide may want is basic. Something you change only because a guide, a pack
// author or a support person told you to, or because you write mods, is
// advanced, and stays out of sight until Advanced settings is switched on.
namespace PortalSettings {

enum class Level { Basic, Advanced };
enum class Kind {
    Toggle,
    // Stored the other way round ("...Disabled"): on in the page means false on disk.
    ToggleInverted,
    Number,
    Text,
    // A web address: gets its closing slash, and plain http only for this PC itself.
    Url,
    // One of a few stored values, each with a short name for the page ("stored=page;...").
    Choice,
    // A web address kept as it is typed, as long as it is one ("https://...").
    Link,
    // An application id Microsoft hands out: five groups of hex digits, version 4.
    ClientId
};
enum class Platform { Any, Linux };

struct CatalogEntry {
    // What the page calls it.
    const char* key;
    // The id of the stored setting, the same one the classic window writes.
    const char* id;
    Kind kind = Kind::Toggle;
    Level level = Level::Advanced;
    int min = 0;
    int max = 0;
    const char* choices = nullptr;
    Platform platform = Platform::Any;
    // For an instance: the switch that makes its own value count. Empty when the
    // value belongs to the instance alone and has no launcher default.
    const char* gate = "";
};

// The launcher's own settings, as defaults for every instance.
const QList<CatalogEntry>& launcherCatalog();
// What one instance can set for itself.
const QList<CatalogEntry>& instanceCatalog();

const CatalogEntry* findEntry(const QList<CatalogEntry>& catalog, const QString& key);
// Every stored id behind one gate, in table order. The whole set is taken over together.
QStringList gateIds(const QList<CatalogEntry>& catalog, const QString& gate);

// { key: "basic" | "advanced" } for a table plus the rows that are written by hand.
QVariantMap levels(const QList<CatalogEntry>& catalog, const QStringList& moreAdvanced = {});
QStringList advancedKeys(const QList<CatalogEntry>& catalog);

// A stored value as the page shows it.
QVariant toPage(const CatalogEntry& entry, const QVariant& stored);
// What the page hands back as it is stored: numbers kept in range, text trimmed,
// addresses tidied. Not valid when the value is not one the setting can take.
QVariant toStored(const CatalogEntry& entry, const QVariant& page);

// "example.org/meta" style addresses the way the launcher wants them.
QString tidyUrl(const QString& text);

// The same checks the classic API page makes with its validators.
bool isLink(const QString& text);
bool isClientId(const QString& text);

// The page's short names for the kinds of mod update on offer, and the list the launcher stores.
QString updateTypesToPage(const QString& stored);
QString updateTypesToStored(const QString& page);

}  // namespace PortalSettings
