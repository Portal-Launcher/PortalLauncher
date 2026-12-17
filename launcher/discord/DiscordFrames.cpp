// SPDX-License-Identifier: GPL-3.0-only
#include "DiscordFrames.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QtEndian>

#include <algorithm>
#include <utility>

namespace PortalDiscord {

QJsonObject Frame::json() const
{
    return QJsonDocument::fromJson(body).object();
}

QByteArray encodeFrame(Op op, const QByteArray& body)
{
    QByteArray out(kFrameHeader, Qt::Uninitialized);
    qToLittleEndian<quint32>(static_cast<quint32>(op), out.data());
    qToLittleEndian<quint32>(static_cast<quint32>(body.size()), out.data() + 4);
    out.append(body);
    return out;
}

QByteArray encodeFrame(Op op, const QJsonObject& body)
{
    return encodeFrame(op, QJsonDocument(body).toJson(QJsonDocument::Compact));
}

void FrameReader::feed(const QByteArray& bytes)
{
    if (!m_broken)
        m_bytes.append(bytes);
}

std::optional<Frame> FrameReader::next()
{
    if (m_broken || m_bytes.size() < kFrameHeader)
        return std::nullopt;
    const quint32 op = qFromLittleEndian<quint32>(m_bytes.constData());
    const quint32 length = qFromLittleEndian<quint32>(m_bytes.constData() + 4);
    if (length > kMaxFrameBody) {
        m_broken = true;
        m_bytes.clear();
        return std::nullopt;
    }
    const qsizetype whole = kFrameHeader + static_cast<qsizetype>(length);
    if (m_bytes.size() < whole)
        return std::nullopt;
    Frame frame;
    frame.op = static_cast<Op>(op);
    frame.body = m_bytes.mid(kFrameHeader, static_cast<qsizetype>(length));
    m_bytes.remove(0, whole);
    return frame;
}

void FrameReader::clear()
{
    m_bytes.clear();
    m_broken = false;
}

QStringList endpointVariables()
{
    return { QStringLiteral("XDG_RUNTIME_DIR"), QStringLiteral("TMPDIR"), QStringLiteral("TMP"), QStringLiteral("TEMP"), QStringLiteral("SNAP") };
}

QStringList endpointFolders(const QMap<QString, QString>& env)
{
    QStringList bases;
    auto base = [&bases](QString folder) {
        while (folder.size() > 1 && folder.endsWith(QLatin1Char('/')))
            folder.chop(1);
        // A relative one would be looked up wherever the launcher happens to run.
        if (folder.startsWith(QLatin1Char('/')) && !bases.contains(folder))
            bases.append(folder);
    };
    base(env.value(QStringLiteral("XDG_RUNTIME_DIR")));
    // Inside a Snap that folder is the Snap's own, one below the person's.
    if (!env.value(QStringLiteral("SNAP")).isEmpty() && !bases.isEmpty()) {
        const QString own = bases.first();
        base(own.left(own.lastIndexOf(QLatin1Char('/'))));
    }
    base(env.value(QStringLiteral("TMPDIR")));
    base(env.value(QStringLiteral("TMP")));
    base(env.value(QStringLiteral("TEMP")));
    base(QStringLiteral("/tmp"));

    // Where the sandboxed builds of Discord put theirs. The last two are newer Flatpaks, which keep the
    // folder a sandbox sees as its runtime folder under this name outside it.
    const QStringList below = { QString(),
                                QStringLiteral("/app/com.discordapp.Discord"),
                                QStringLiteral("/app/dev.vencord.Vesktop"),
                                QStringLiteral("/snap.discord"),
                                QStringLiteral("/snap.discord-canary"),
                                QStringLiteral("/.flatpak/com.discordapp.Discord/xdg-run"),
                                QStringLiteral("/.flatpak/dev.vencord.Vesktop/xdg-run") };
    QStringList out;
    for (const QString& folder : std::as_const(bases)) {
        for (const QString& part : below)
            out.append(folder + part);
    }
    return out;
}

QStringList endpointsHere()
{
    QStringList out;
#ifdef Q_OS_WIN
    for (int i = 0; i < kEndpoints; i++)
        out.append(QStringLiteral("discord-ipc-%1").arg(i));
#else
    QMap<QString, QString> env;
    for (const QString& name : endpointVariables())
        env.insert(name, qEnvironmentVariable(name.toLatin1().constData()));
    for (const QString& folder : endpointFolders(env)) {
        if (!QFileInfo(folder).isDir())
            continue;
        for (int i = 0; i < kEndpoints; i++) {
            const QString socket = folder + QStringLiteral("/discord-ipc-%1").arg(i);
            if (QFileInfo::exists(socket))
                out.append(socket);
        }
    }
#endif
    return out;
}

qint64 retryDelayMs(int failures)
{
    const int doublings = std::clamp(failures - 1, 0, 5);
    return std::min<qint64>(5'000LL << doublings, 120'000);
}

qint64 Pacer::waitMs(qint64 now) const
{
    return m_last ? std::max<qint64>(0, *m_last + kGapMs - now) : 0;
}

}  // namespace PortalDiscord
