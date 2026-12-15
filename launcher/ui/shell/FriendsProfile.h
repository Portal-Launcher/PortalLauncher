// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace Portal {

// One Minecraft player as a friend's profile shows them: who they are now, and every name,
// skin and cape Portal has seen on them, with when. Made by QML for the profile that is open
// and gone when it closes. It asks Mojang only while `watching` is on, and only when what is
// known is older than a profile should show; everything else comes from the record on disk.
//
// names:  [{ name, first, last, how, dated, current }], newest first
// skins:  [{ key, file, slim, legacy, fallback, first, last, spells, current, cape, capeFile }], newest first
// capes:  [{ key, file, scale, frames, first, last, spells, current }], newest first
// met:    [{ instance, first, last }], newest first
class PlayerProfile : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString uuid READ uuid WRITE setUuid NOTIFY uuidChanged)
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)
    Q_PROPERTY(QString dashedUuid READ dashedUuid NOTIFY uuidChanged)
    // Something about them is on record, from Mojang or from Portal's own sightings.
    Q_PROPERTY(bool known READ known NOTIFY changed)
    // "idle", "queued", "asking", "offline", "limited", "missing" or "failed".
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(double retryAt READ retryAt NOTIFY changed)
    Q_PROPERTY(double checkedAt READ checkedAt NOTIFY changed)
    // When Portal first saw anything of them; 0 when nothing is dated.
    Q_PROPERTY(double since READ since NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QVariantList names READ names NOTIFY changed)
    Q_PROPERTY(QVariantList skins READ skins NOTIFY changed)
    Q_PROPERTY(QVariantList capes READ capes NOTIFY changed)
    Q_PROPERTY(QVariantList met READ met NOTIFY changed)
    // What they wear now: { key, file, slim, legacy, fallback, first, last }, empty until known.
    Q_PROPERTY(QVariantMap wearing READ wearing NOTIFY changed)
    // On their back now: { key, file, scale, frames, first }, empty for none or not known yet.
    Q_PROPERTY(QVariantMap cape READ cape NOTIFY changed)
    // Mojang said it has no player with this UUID the last time it was asked.
    Q_PROPERTY(bool missing READ missing NOTIFY changed)
    // Mojang has said at least once whether they wear a cape.
    Q_PROPERTY(bool capeKnown READ capeKnown NOTIFY changed)
    // The record on disk: "loading", "ready", "setAside", "newer" or "unwritable".
    Q_PROPERTY(QString logState READ logState NOTIFY changed)
    Q_PROPERTY(QString setAside READ setAside NOTIFY changed)

   public:
    explicit PlayerProfile(QObject* parent = nullptr);

    QString uuid() const { return m_uuid; }
    void setUuid(const QString& uuid);
    bool watching() const { return m_watching; }
    void setWatching(bool watching);
    QString dashedUuid() const;

    bool known() const { return m_known; }
    QString status() const;
    double retryAt() const;
    double checkedAt() const { return m_checkedAt; }
    double since() const { return m_since; }
    QString name() const { return m_name; }
    QVariantList names() const { return m_names; }
    QVariantList skins() const { return m_skins; }
    QVariantList capes() const { return m_capes; }
    QVariantList met() const { return m_met; }
    QVariantMap wearing() const { return m_wearing; }
    QVariantMap cape() const { return m_cape; }
    bool capeKnown() const { return m_capeKnown; }
    bool missing() const { return m_missing; }
    QString logState() const;
    QString setAside() const;

    // Asks Mojang again now: Try again after no answer, or a profile left open a long while.
    Q_INVOKABLE void checkNow();
    // Puts text on the clipboard. A scripted run keeps it instead (lastCopied), the clipboard being the owner's.
    Q_INVOKABLE void copy(const QString& text);
    Q_INVOKABLE QString lastCopied() const { return m_lastCopied; }

   signals:
    void uuidChanged();
    void watchingChanged();
    void changed();

   private:
    void rebuild();
    void ask();

    QString m_uuid;
    bool m_watching = false;
    bool m_known = false;
    double m_checkedAt = 0;
    double m_since = 0;
    QString m_name;
    QVariantList m_names;
    QVariantList m_skins;
    QVariantList m_capes;
    QVariantList m_met;
    QVariantMap m_wearing;
    QVariantMap m_cape;
    bool m_capeKnown = false;
    bool m_missing = false;
    QString m_lastCopied;
};

}  // namespace Portal
