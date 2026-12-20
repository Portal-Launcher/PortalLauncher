// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

namespace PortalAccount {
class Account;
}

// The stats agent (libraries/portal-stats-agent): the small -javaagent that keeps a player's statistics and
// advancements on servers, which the game itself keeps only on the server. Whether it goes into a launch, and
// which jar. Whether statistics are on for the account is PlayStats's to say; this is everything else.
namespace PortalAccount::StatsAgent {

// The instance setting that keeps the agent out of every launch of that instance.
inline constexpr const char* kOffSetting = "NoPortalAgent";

// The Java versions (major) the agent was built for and checked on, every one of them, in the "Checks" job of
// .github/workflows/stats-agent.yml. Another Java gets no agent until it is checked there too.
bool javaChecked(int major);

// Whether `jar` holds exactly the agent this launcher was built with: its SHA-256 is written into the launcher
// when it is built (PortalStatsAgentHash.h), so a jar changed or swapped on disk is never put into a game.
bool isShipped(const QByteArray& jar);

// The agent's jar next to the launcher's other jars, when it is there and is the one this build shipped;
// empty otherwise.
QString jar();

// Whether the service lets the agent in: the "statsAgent" flag of its hello, true when the hello does not say.
bool allowedBy(const QJsonObject& hello);
// Keeps what the service said about the agent, for the account it was said to. Service calls it with every hello
// ({t:"hello", statsAgent:false|true}, saying nothing lets it in again) and with the admin's switch, which goes to
// every open line the moment it is flipped ({t:"statsAgent", on:false|true}, no `on` lets it in). Other messages
// change nothing.
void hear(Account& account, const QJsonObject& message);
// What the service last said for this account: true unless its last hello said no. Kept on this PC, so it holds
// for the next launch even when that launch has no connection.
bool allowed(Account& account);

// The jar to add to a launch, or empty when the agent stays out of it, with why in `why`, in a few words for the
// launch log. From what it is decided on: the instance's "No Portal agent" (kOffSetting), its Java's major version,
// and what the service last said (allowed). PlayStats::agentArgument calls it once it knows statistics are on for
// the player; nothing else adds the agent.
QString jarFor(bool instanceOff, int javaMajor, bool allowed, QString* why);
// Why the agent stays out, from what it is decided on; empty when it goes in.
QString heldBack(bool instanceOff, int javaMajor, bool allowed, bool jarThere);

// The argument that adds the agent to the game's Java.
QString argument(const QString& jar);

}  // namespace PortalAccount::StatsAgent
