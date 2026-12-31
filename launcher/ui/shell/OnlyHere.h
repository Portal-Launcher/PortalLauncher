// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include "KeptFile.h"

namespace Portal {

// What would be lost with this PC: worlds that nobody else has and of which no copy lies on another drive, and the mods and
// packs in the player's instances that no site can give back. Only for reading; the ways out of it are elsewhere.
class OnlyHere : public QObject {
    Q_OBJECT
    // "" until the first look, "looking", "known"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // Last played first: { instanceId, instance, folder, name, played, copied }, times in ms since 1970, `copied` 0 for
    // never. One that was copied before it was last played is still in the list.
    Q_PROPERTY(QVariantList worlds READ worlds NOTIFY changed)
    // Names of files in the saved instances that come from no site.
    Q_PROPERTY(QStringList files READ files NOTIFY changed)

   public:
    static constexpr int FormatVersion = 1;

    static OnlyHere* get();

    QString state() const { return m_state; }
    QVariantList worlds() const { return m_worlds; }
    QStringList files() const { return m_files; }

    // Reads the saves folders on a worker.
    Q_INVOKABLE void look();
    // A copy of that world was written to `file`. It counts when it lies somewhere else than the world itself.
    void copied(const QString& worldDir, const QString& file);
    // Whether `file` outlives the drive `place` is on: another drive, or a folder some service keeps in step.
    static bool elsewhere(const QString& file, const QString& place);

   signals:
    void changed();

   private:
    explicit OnlyHere(QObject* parent);
    bool takeIn(const QByteArray& data);
    void save();

    QString m_state;
    QVariantList m_worlds;
    QStringList m_files;
    KeptFile m_file;
    // By the world's folder: { file, at }.
    QJsonObject m_copies;
    // Written by a newer Portal: read, never written.
    bool m_newer = false;
};

}  // namespace Portal
