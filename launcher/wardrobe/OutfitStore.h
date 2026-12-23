// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "KeptFile.h"

// What the wardrobe remembers that the skins folder has no place for: outfits
// (a skin with an arm style and a cape, optionally tied to instances) and where
// each skin came from. One small JSON file in the data folder, written a moment
// after a change. A file that cannot be read is set aside as a .bad copy and
// the store starts empty, so a damaged file never takes the wardrobe down.
namespace Wardrobe {

struct Outfit {
    QString id;
    QString name;
    QString skin;  // the saved skin's name
    bool slim = false;
    QString capeId;
    QStringList instances;  // instance ids that put this outfit on at launch
};

class OutfitStore : public QObject {
    Q_OBJECT

   public:
    // Bumped when the file's shape changes in a way an older launcher would misread.
    static constexpr int FormatVersion = 1;

    explicit OutfitStore(const QString& path, QObject* parent = nullptr);
    ~OutfitStore() override;

    const QList<Outfit>& outfits() const { return m_outfits; }
    const Outfit* find(const QString& id) const;

    Outfit add(const QString& name, const QString& skin, bool slim, const QString& capeId);
    bool rename(const QString& id, const QString& name);
    bool remove(const QString& id);
    // Another skin, arm style or cape for an outfit that is here.
    bool dress(const QString& id, const QString& skin, bool slim, const QString& capeId);

    // An instance wears one outfit at most, so the instances given here leave any other outfit.
    bool assign(const QString& id, const QStringList& instances);
    // The outfit an instance switches to at launch, or null.
    const Outfit* forInstance(const QString& instanceId) const;

    // A skin changed its name: outfits and notes follow it.
    void skinRenamed(const QString& from, const QString& to);
    // A skin is gone, and so are the outfits made of it. Returns their ids.
    QStringList skinRemoved(const QString& name);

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
    // It was taken away here, not merely missing. Its id may go to another one after this.
    void removed(const QString& id);
    // Outfits changed (notes about skins do not count).
    void changed();

   private:
    void load();
    // Puts what the file says under what is here already.
    bool takeIn(const QByteArray& data);
    void damaged();
    QByteArray serialize() const;
    void touch(bool notify = true);
    int indexOf(const QString& id) const;
    QString freshId() const;

    QString m_path;
    KeptFile m_file;
    QList<Outfit> m_outfits;
    QHash<QString, QString> m_origins;
    WayBack m_wayBack;
    bool m_wayBackSaid = false;  // here, so the file does not say otherwise
    QTimer m_saveTimer;
    bool m_dirty = false;
    QString m_setAside;
};

}  // namespace Wardrobe
