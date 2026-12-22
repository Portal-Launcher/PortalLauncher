// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>

// portal-agent.jar runs inside the game, so it is only handed to one when it is, byte for byte, the jar this build made.
namespace Runtime::AgentJar {

enum class State { Shipped, Missing, Different };

bool isShipped(const QByteArray& jar);

// Reads the whole file, so not on the window's thread. An empty path is a missing one.
State check(const QString& path);

}  // namespace Runtime::AgentJar
