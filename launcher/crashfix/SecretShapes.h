// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QRegularExpression>

// What gives a secret away by its looks alone, wherever it stands. One copy of the patterns: LogScrub takes them out
// of logs, SecretScan looks for them in what leaves the PC.
namespace SecretShapes {

// A JWT, Microsoft's two kinds of token, and the keys of GitHub, Modrinth and CurseForge.
const QList<QRegularExpression>& tokens();

// The address of a Discord webhook: whoever has it can write in the channel.
const QRegularExpression& webhook();

// The token of a Discord bot, which mods that join a server to a Discord channel are set up with.
const QRegularExpression& discordBot();

// "://name:" and the password in front of an address, as captures 1 and 2; the match ends with the @.
const QRegularExpression& passwordInAddress();

// The first line of a private key written out as text.
const QRegularExpression& privateKey();

}  // namespace SecretShapes
