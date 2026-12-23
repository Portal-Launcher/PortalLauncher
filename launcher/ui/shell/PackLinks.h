// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>

#include "modplatform/import_launchers/LauncherScanner.h"

namespace Portal {

class Library;
class NoticeCentre;
class Window;

// Packs that came in from another launcher before Portal took along which pack they are. Where that launcher still has the
// same one, the bell offers once to connect them, so that they get their updates. Nothing is sent anywhere to find out.
class PackLinks : public QObject {
    Q_OBJECT
   public:
    static void startFor(Window* window);

    // One instance here that belongs to no pack.
    struct Mine {
        QString id;
        QString name;
        QString mcVersion;
        QString modsFolder;
    };
    // The one it was made from, by its name, its game version and the mods in it. Two that fit are none.
    static QHash<QString, LauncherImport::FoundInstance> match(const QList<Mine>& mine, const QList<LauncherImport::FoundInstance>& found);

   private:
    explicit PackLinks(Window* window);

    void look(bool connectThem);
    void offer(const QHash<QString, LauncherImport::FoundInstance>& links);
    void connectAll(const QHash<QString, LauncherImport::FoundInstance>& links);

    Library* m_library;
    bool m_looking = false;
    QHash<QString, LauncherImport::FoundInstance> m_links;
};

}  // namespace Portal
