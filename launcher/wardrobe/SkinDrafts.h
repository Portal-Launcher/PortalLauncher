// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QFutureWatcher>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "KeptFile.h"

// What has been painted on a skin and not saved yet, kept in a small file while it is being painted. However
// Portal comes to close (its window, a starting game, Windows, an update, a crash), the drawing is there again
// the next time the skin is opened. It goes once the edit is saved or thrown away.
namespace Wardrobe {

class SkinDrafts : public QObject {
    Q_OBJECT

   public:
    struct Draft {
        QImage picture;
        bool slim = false;
        qint64 at = 0;  // milliseconds since the epoch
        bool isEmpty() const { return picture.isNull(); }
    };

    explicit SkinDrafts(const QString& path, QObject* parent = nullptr);
    ~SkinDrafts() override;

    // The skins with something unsaved, the last one painted on first.
    QStringList skins() const;
    Draft draft(const QString& skin) const { return m_drafts.value(skin); }

    // Called for every stroke: the file follows a moment later, written on another thread.
    void keep(const QString& skin, const QImage& picture, bool slim);
    Draft take(const QString& skin);
    // Puts back what take() handed out.
    void restore(const QString& skin, const Draft& draft);
    void skinRenamed(const QString& from, const QString& to);

    // Writes now, on this thread. False when that did not work; it is tried again later.
    bool flush();

   private:
    using Drafts = QHash<QString, Draft>;

    static QByteArray serialize(const Drafts& drafts);
    bool takeIn(const QByteArray& data);
    // Whether the file may be written now; asks again later when not.
    bool ready();
    void touch();
    void write();
    void written(const QString& why);

    KeptFile m_file;
    Drafts m_drafts;
    QTimer m_timer;
    QFutureWatcher<QString> m_writer;
    bool m_writing = false;
    bool m_dirty = false;
};

}  // namespace Wardrobe
