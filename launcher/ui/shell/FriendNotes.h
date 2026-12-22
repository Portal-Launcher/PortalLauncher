// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace Portal {

class Store;

// What the player keeps about their friends for themselves: who is a favourite, what they call somebody, the labels
// they put on people, and whose open world they want to hear about. Nobody else ever sees any of it. It is kept for
// each account on this PC, and with a Portal account it follows the player to their other PCs, one person at a time,
// the newest change winning.
//
// A name given here is only ever shown beside the real one, or in lists. Questions about letting somebody in use the
// name Minecraft vouches for.
class FriendNotes : public QObject {
    Q_OBJECT
    // Every label in use, in alphabetical order.
    Q_PROPERTY(QStringList labels READ labels NOTIFY changed)
    Q_PROPERTY(int favorites READ favorites NOTIFY changed)

   public:
    static constexpr int kNameLength = 32;
    static constexpr int kLabelLength = 24;
    static constexpr int kLabelsEach = 8;

    // One for the launcher, whichever window asks first.
    static FriendNotes* on(Store* store);

    // Whose notes these are. Changes with the account the friends page shows.
    void setAccount(const QString& accountId);

    QStringList labels() const;
    int favorites() const;

    // { favorite, nick, labels, bell }, with every field there.
    Q_INVOKABLE QVariantMap of(const QString& userId) const;
    Q_INVOKABLE void setFavorite(const QString& userId, bool on);
    // Shortened to what fits, and nothing but spaces takes it off.
    Q_INVOKABLE void setNick(const QString& userId, const QString& nick);
    Q_INVOKABLE void setLabels(const QString& userId, const QStringList& labels);
    Q_INVOKABLE void setBell(const QString& userId, bool on);

    // Somebody this PC has seen in a game, whom the player does not want to be offered again.
    void notThisPlayer(const QString& uuid, bool hidden);
    bool isNotOffered(const QString& uuid) const;

   signals:
    void changed();

   private:
    explicit FriendNotes(Store* store);
    void followAccount();
    QJsonObject all(const QString& accountId) const;
    void write(const QString& accountId, const QJsonObject& all);
    void change(const QString& userId, const QString& field, const QJsonValue& value);

    QPointer<Store> m_store;
    QString m_account;
};

}  // namespace Portal
