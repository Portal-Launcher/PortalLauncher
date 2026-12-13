// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QVariantMap>

// What adding a set of favorites to one instance would do, worked out before
// anything is downloaded, so the dialog can say it first.
namespace Favorites {

// What is known about one favorite and the instance it is aimed at.
struct Fact {
    QString key;    // the listing an install would use
    QString title;
    QString type;
    bool gone = false;        // neither site has it any more
    QString goneFrom;         // "modrinth" or "curseforge" when only one site was asked and it said so
    bool known = true;        // its game versions and loaders are saved (false: starred offline, not checked yet)
    QString state;            // Discover's: available, installed, update, incompatible
    QString reason;           // why it does not fit, in Discover's words
    QString detail;
    bool shaderLoader = true;  // for a shader: whether the instance has something that loads shaders
};

struct Step {
    QString key;
    QString title;
    QString type;
    QString note;    // a short word on a row that will be added
    QString reason;  // why a row will not be
    QString detail;
};

struct Plan {
    QList<Step> add;
    QList<Step> there;    // already in the instance
    QList<Step> wontFit;
    QList<Step> gone;
    QList<Step> packs;    // modpacks are made as their own instance
    int updates = 0;      // of `there`, how many have a newer version
    int total() const { return static_cast<int>(add.size() + there.size() + wontFit.size() + gone.size() + packs.size()); }
};

Plan plan(const QList<Fact>& facts);

// One mod as the instance has it, for telling whether shaders can load.
struct ModSeen {
    QString modId;     // what the mod calls itself in its own metadata; empty when that was not read
    QString fileName;
    bool enabled = true;
};
// Whether something among these loads shader packs (Iris, Oculus, OptiFine). A mod's own id decides
// when it was read; its file name only stands in for one whose id was not.
bool loadsShaders(const QList<ModSeen>& mods);

QVariantMap toVariant(const Plan& plan);

}  // namespace Favorites
