// SPDX-License-Identifier: GPL-3.0-only
#include "AgentJar.h"

#include <QCryptographicHash>
#include <QFile>

#include "PortalAgentHash.h"

namespace Runtime::AgentJar {

namespace {

// Far more than the agent will ever be: a file this big is not it, and is not read.
constexpr qint64 kJarAtMost = 16 * 1024 * 1024;

}  // namespace

bool isShipped(const QByteArray& jar)
{
    static const QByteArray shipped = QByteArrayLiteral(PORTAL_AGENT_SHA256);
    return shipped.size() == 64 && QCryptographicHash::hash(jar, QCryptographicHash::Sha256).toHex() == shipped;
}

State check(const QString& path)
{
    QFile file(path);
    if (path.isEmpty() || !file.exists())
        return State::Missing;
    if (file.size() > kJarAtMost || !file.open(QIODevice::ReadOnly))
        return State::Different;
    return isShipped(file.readAll()) ? State::Shipped : State::Different;
}

}  // namespace Runtime::AgentJar
