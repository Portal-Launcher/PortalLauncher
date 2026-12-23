// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>

namespace Portal {

class WardrobeBackend;

// The wardrobe on the player's other PCs: saved skins with their names, arm styles, capes and favourites, and the outfits
// with the packs they belong to. When something was worn stays on this PC.
//
// The skins folder is one for the PC, the account one of several on it. What came with an account, or was there when it was
// the first to follow, is that account's; somebody else signing in on this PC does not find it in theirs.
//
// One for the launcher; it works through whichever window's wardrobe is there.
class WardrobeFollow : public QObject {
    Q_OBJECT
    // So many skins are on this PC only, because there are more than go along.
    Q_PROPERTY(int left READ left NOTIFY changed)
    // The account had no room for more pictures.
    Q_PROPERTY(bool full READ full NOTIFY changed)

   public:
    static WardrobeFollow* get();
    static void start();

    int left() const { return m_left; }
    bool full() const;
    // The files on the account that hold its pictures.
    static QStringList files();

   signals:
    void changed();

   private:
    explicit WardrobeFollow(QObject* parent);

    struct Skin {
        QString name;
        QString path;
        QString pic;
        bool slim = false;
        QString capeId;
        bool favourite = false;
        qint64 added = 0;
    };

    bool on() const;
    bool idle() const;
    QJsonObject record() const;
    void setRecord(const QJsonObject& record);
    static QJsonObject there();

    void attach();
    void scan();
    void scanned(const QList<Skin>& skins);
    QJsonObject read() const;
    void apply(const QJsonObject& changed);
    void work();
    void settleWork(const QStringList& done);
    void fetch(const QString& file);
    QString twinOf(const QString& id, const QString& pic) const;
    void rest();
    bool takeSkin(const QString& id, const QJsonObject& value, const QByteArray& png);
    bool takeOutfit(const QString& id, const QJsonObject& value);
    void tie();
    void upload();
    void put(const QByteArray& file, const QStringList& ids);
    void gone(const QStringList& names);
    void outfitGone(const QString& local);

    QPointer<WardrobeBackend> m_wardrobe;
    QTimer m_scanSoon;
    QTimer m_clock;
    bool m_scanning = false;
    bool m_again = false;
    // Whose record the last scan was put to; empty before the first.
    QString m_scannedFor;
    QList<Skin> m_skins;
    // Pictures by path: the time and size of the file they were read from, and what they are.
    QHash<QString, QPair<QString, QString>> m_pics;
    // Files from the account that several skins are in, for as long as the work goes on.
    QHash<QString, QByteArray> m_files;
    QSet<QString> m_missing;
    bool m_fetching = false;
    bool m_working = false;
    bool m_sending = false;
    bool m_kept = false;
    int m_left = 0;
};

}  // namespace Portal
