// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

#include <functional>

namespace PrivateServers {
class Store;
}

// What the statistics leave out for a server that is kept private: a session keeps "played on a server" without its
// name, and what was counted on that server is not sent at all.
namespace PortalAccount {

// Sessions that wait to be sent, with the names of private servers taken out: one may have been made private after it
// was played on.
QJsonArray sessionsWithoutPrivate(const QJsonArray& sessions, const PrivateServers::Store& servers);
// The worlds and servers that wait to be sent, by their key, without the private servers.
QJsonObject worldsWithoutPrivate(const QJsonObject& worlds, const PrivateServers::Store& servers);

// Whether `name` is where a private server's own name leads. Older versions of the game write that second name to
// their log, not the one the player typed. Asks the system's name service, and only when a server is kept private;
// an answer that does not come counts as yes. `then` runs on the thread of `context`.
void behindPrivate(const QString& name, QObject* context, const std::function<void(bool)>& then);

}  // namespace PortalAccount
