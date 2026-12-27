// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

#include "KeptFile.h"

// Small things the wardrobe remembers about each saved skin: whether it is a
// favourite and when it was last put on the account. Kept in a file of its own
// beside the wardrobe's other one, written a moment after a change. A file that cannot be
// read is ignored: these are conveniences, and losing them loses no skin.
namespace Wardrobe {

class SkinNotes : public QObject {
    Q_OBJECT

   public:
    struct Note {
        bool favourite = false;
        qint64 worn = 0;  // milliseconds since the epoch, 0 for never
        bool isEmpty() const { return !favourite && worn == 0; }
    };

    explicit SkinNotes(const QString& path, QObject* parent = nullptr);
    ~SkinNotes() override;

    Note note(const QString& skin) const { return m_notes.value(skin); }
    bool favourite(const QString& skin) const { return m_notes.value(skin).favourite; }
    qint64 worn(const QString& skin) const { return m_notes.value(skin).worn; }

    void setFavourite(const QString& skin, bool on);
    void markWorn(const QString& skin, qint64 when);
    // Puts back what take() handed out, for a skin that was deleted and then brought back.
    void restore(const QString& skin, const Note& note);
    Note take(const QString& skin);
    void skinRenamed(const QString& from, const QString& to);

    bool flush();
    QString path() const { return m_path; }

   signals:
    void changed();

   private:
    void load();
    void touch();

    bool takeIn(const QByteArray& data);

    QString m_path;
    KeptFile m_file;
    QHash<QString, Note> m_notes;
    QTimer m_saveTimer;
    bool m_dirty = false;
};

}  // namespace Wardrobe