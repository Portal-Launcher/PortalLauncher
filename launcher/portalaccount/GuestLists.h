// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QSet>
#include <QString>

#include <functional>
#include <optional>

// Who may come into each world of this account on this PC, as its owner chose it for that world. Plain data and rules,
// no network and no window, so it can be tested.
namespace PortalAccount {

// Which world is open. An ordinary one goes by its instance and folder, one friends keep going together by its ID.
struct WorldKey {
    QString instance;
    QString folder;
    // When the folder was made, in ms, or 0 where that can't be read. Another world under the same name is another world.
    qint64 born = 0;
    QString shared;

    bool known() const { return !shared.isEmpty() || (!instance.isEmpty() && !folder.isEmpty()); }
    QString text() const { return shared.isEmpty() ? instance + QLatin1Char('/') + folder : QStringLiteral("shared/") + shared; }
    bool operator==(const WorldKey& other) const = default;
};

class GuestLists {
   public:
    struct Choice {
        QString who;  // "off", "ask", "list" or "friends"
        QSet<QString> people;
        bool operator==(const Choice& other) const = default;
    };

    static GuestLists read(const QJsonValue& kept);
    // Nothing when what was kept is of a newer Portal: it stays as that one left it.
    std::optional<QJsonObject> json() const;

    std::optional<Choice> of(const WorldKey& world) const;
    void choose(const WorldKey& world, const Choice& choice, qint64 now);
    // Whoever is no friend any more is on no list either: a friend again later, they are picked again. True when somebody
    // was taken off one.
    bool keepOnly(const std::function<bool(const QString& id)>& stays);
    // Nobody anywhere, until a world is opened again by itself.
    void clear();
    bool empty() const { return m_worlds.isEmpty(); }

    // What is in force. `account` is what the account says for its worlds in general, `world` nothing while Portal can't
    // tell which one is open. A world nobody chose for never starts wider than "ask": what one world is for says nothing
    // about another. A shared one has its own people, and they come in as the account says.
    static Choice inForce(const QString& account, const WorldKey& world, const std::optional<Choice>& choice);

   private:
    QJsonObject m_worlds;
    bool m_newer = false;
};

}  // namespace PortalAccount
