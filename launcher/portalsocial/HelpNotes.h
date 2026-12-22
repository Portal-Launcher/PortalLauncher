// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

#include <optional>

#include "HelpReport.h"
#include "PackChanges.h"
#include "minecraft/sync/OptionsDocument.h"

namespace PortalSocial {

// What a friend's help changed in an instance and what was there before, so that it can be undone after the game was
// played, after the launcher was closed, and after the help itself is over.
struct HelpChange {
    // The letter it came with, and which of its fixes it is: "letter/2".
    QString key;
    QString by;
    double at = 0;
    HelpFix fix;
    // What was there. memory: { mb, own, to }. java: { path }. render, simulation: { value }. shader: { file, value }.
    // off: { rel }. pack: { changes, off }. chip: nothing.
    QJsonObject was;

    QJsonObject json() const;
    // Nothing for anything Portal did not write like this itself.
    static std::optional<HelpChange> read(const QJsonObject& from);
};

// Kept beside the instance, and never in a copy, a zip or an import of it.
class HelpNotes {
   public:
    static constexpr int Kept = 24;

    explicit HelpNotes(const QString& instanceRoot);
    static QString path(const QString& instanceRoot);
    static void forget(const QString& instanceRoot);

    const QList<HelpChange>& all() const { return m_all; }  // oldest first
    const HelpChange* find(const QString& key) const;
    // False when it could not be written down: then nothing may be changed either.
    bool add(const HelpChange& change);
    bool take(const QString& key);

   private:
    bool write() const;

    QString m_root;
    QList<HelpChange> m_all;
};

// One value in a settings file of the game or of a shader mod, with everything else left as it is.
struct Swapped {
    QString problem;
    // What was there; a value that wasn't there at all is a null string.
    QString was;
};
// `only`: nothing is changed unless this is what it is now.
Swapped swapValue(const QString& path, Sync::OptionsDocument::Syntax syntax, const QString& key, const QString& to, const std::optional<QString>& only = {});

// The way back from changes that were put into an instance: what came is switched off, what moved goes back.
QList<PackChange> wayBack(const QList<PackChange>& changes);

}  // namespace PortalSocial
