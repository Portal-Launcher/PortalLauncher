// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QString>
#include <QTimer>

#include "KeptFile.h"

// What the wardrobe remembers that the skins folder has no place for: where each
// skin came from, and the way back from a skin put on from somebody's profile.
// One small JSON file in the data folder, written a moment after a change. A file
// that cannot be read is set aside as a .bad copy and this starts empty, so a
// damaged file never takes the wardrobe down.
//
// The wardrobe once had outfits, and they were in this file too. The ones people
// saved then stay in it as they are, so an older Portal still finds them.
namespace Wardrobe {

class WardrobeFile : public QObject {
    Q_OBJECT

   public:
    // Bumped when the file's shape changes in a way an older launcher would misread.
    static constexpr int FormatVersion = 1;

    explicit WardrobeFile(const QString& path, QObject* parent = nullptr);
    ~WardrobeFile() override;

    // A skin changed its name: what is known about it follows.
    void skinRenamed(const QString& from, const QString& to);
    void skinRemoved(const QString& name);

    // "file", "player", "url", "account", "copy" or "editor"; empty when not known.
    QString origin(const QString& skin) const { return m_origins.value(skin); }
    void setOrigin(const QString& skin, const QString& origin);

    // The skin that was put on from somebody's profile, and what the history calls the one that was on before it. Kept
    // until another is worn, so the way back is still there after a restart.
    struct WayBack {
        QString skin;
        QString before;
    };
    const WayBack& wayBack() const { return m_wayBack; }
    // `skin` was put on. `before` is what was on when it came from somebody's profile, empty when it did not: another skin
    // of their own ends the way back, and another cape on the same skin leaves it.
    void wore(const QString& skin, const QString& before);

    // Writes now if there is anything to write. False when the write failed (it is tried again later).
    bool flush();

    QString path() const { return m_path; }
    bool isDirty() const { return m_dirty; }
    // Where an unreadable file went, empty when nothing was set aside.
    QString setAsidePath() const { return m_setAside; }

   signals:
    // The file could not be read at first, and now it could: it knows more than it did.
    void readLate();

   private:
    void load();
    // Puts what the file says under what is here already.
    bool takeIn(const QByteArray& data);
    void damaged();
    QByteArray serialize() const;
    void touch();

    QString m_path;
    KeptFile m_file;
    QJsonArray m_outfits;
    QHash<QString, QString> m_origins;
    WayBack m_wayBack;
    bool m_wayBackSaid = false;  // here, so the file does not say otherwise
    QTimer m_saveTimer;
    bool m_dirty = false;
    QString m_setAside;
};

}  // namespace Wardrobe
