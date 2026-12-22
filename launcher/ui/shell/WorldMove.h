// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>

#include "KeptFile.h"

class QJsonArray;

namespace Portal {

class Library;

// An instance that goes to the version one of its worlds was tried on needs the mods it was tried with before anyone opens
// a world in it. What is to be done is written down before the version changes: neither a closed page, nor a lost
// connection, nor a power cut leaves an instance half way without anybody knowing.
class WorldMove : public QObject {
    Q_OBJECT

   public:
    WorldMove(Library* library, QObject* parent);
    ~WorldMove() override;
    // Nothing without a window.
    static WorldMove* active() { return s_active; }

    // Where files only a person can download are kept until the instance has them.
    static QString handFolder();

    // `bring` is what WorldTrial::result() says about the mods. Empty when it is written down, else why not.
    QString plan(const QString& instanceId, const QString& worldFolder, const QString& minecraft, const QJsonObject& bring);
    // The version did not change after all, or the player sees to the mods themself.
    void drop(const QString& instanceId);

    // It is on the new version and its mods are not.
    bool owes(const QString& instanceId) const;
    bool bringing(const QString& instanceId) const { return m_bringing.contains(instanceId); }
    // How many of them did not get there, -1 for all or when nobody knows. Only says something while it owes.
    int left(const QString& instanceId) const { return m_left.value(instanceId, -1); }
    // `seen`: whoever asked shows how it went, so the bell only lists it. Ends in `brought`.
    void bring(const QString& instanceId, bool seen = false);

   signals:
    void changed(const QString& instanceId);
    void brought(const QString& instanceId, bool all);

   private:
    void begin();
    void ended(const QString& instanceId, int left, bool seen);
    void tell(const QString& instanceId, bool now);
    QString save();

    static WorldMove* s_active;
    Library* m_library;
    KeptFile m_file;
    QJsonObject m_moves;  // instance id -> { world, minecraft, off, taken, at }
    QSet<QString> m_bringing;
    QHash<QString, int> m_left;
    bool m_begun = false;
};

}  // namespace Portal
