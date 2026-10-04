// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QVariantList>

#include "palette/PaletteIndex.h"

namespace Portal {

class Library;

// What the command palette finds inside the instances: worlds, servers and mods
// across the whole library. The files are read on a worker thread when the
// palette opens (and again only for instances whose folders changed), and a
// search is a walk over what is in memory.
class PaletteBackend : public QObject {
    Q_OBJECT
    // Counts up when a read has brought something new, so an open palette searches again.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    // False until the instances have been read once.
    Q_PROPERTY(bool ready READ ready NOTIFY changed)

   public:
    explicit PaletteBackend(Library* library, QObject* parent = nullptr);

    int revision() const { return m_revision; }
    bool ready() const { return m_ready; }

    // Reads the instances again where their folders changed. Cheap to call often.
    Q_INVOKABLE void refresh();
    // Up to `perKind` worlds, then servers, then mods that match every word of `text`:
    // [{ kind: "world" | "server" | "mod", instanceId, instanceName, name, key, off }]
    // `key` is the save folder, the server address or the mod's file name.
    Q_INVOKABLE QVariantList find(const QString& text, int perKind) const;

   signals:
    void changed();

   private:
    struct Result {
        QHash<QString, Palette::InstanceScan> scans;
    };
    void arrived(const Result& result);

    Library* m_library;
    QHash<QString, Palette::InstanceScan> m_scans;
    int m_revision = 0;
    bool m_ready = false;
    bool m_busy = false;
    bool m_again = false;
};

}  // namespace Portal
