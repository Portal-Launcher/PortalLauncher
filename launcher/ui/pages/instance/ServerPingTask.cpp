#include <QJsonArray>
#include <QRegularExpression>
#include <QTimer>

#include <Json.h>
#include "McClient.h"
#include "McResolver.h"
#include "Result.h"
#include "ServerPingTask.h"

namespace {
unsigned getOnlinePlayers(const QJsonObject& data)
{
    auto res = Json::requireObject(data, "players").and_then([](const auto& v) { return Json::requireInteger(v, "online"); });
    if (!res) {
        qWarning() << "server ping failed to parse response" << res.error();
        return 0;
    }
    return res.value();
}
}  // namespace

// The description can be a plain string or a chat component tree; flatten it to text
static QString flattenChatComponent(const QJsonValue& value)
{
    if (value.isString())
        return value.toString();
    if (value.isArray()) {
        QString out;
        for (const auto& entry : value.toArray())
            out += flattenChatComponent(entry);
        return out;
    }
    if (value.isObject()) {
        auto obj = value.toObject();
        QString out = obj.value("text").toString();
        if (obj.contains("extra"))
            out += flattenChatComponent(obj.value("extra"));
        return out;
    }
    return QString();
}

// Strip legacy formatting codes (section sign + one character)
static QString stripLegacyFormatting(QString text)
{
    static const QRegularExpression s_legacyCodes(QStringLiteral("§."));
    return text.remove(s_legacyCodes).trimmed();
}

QStringList ServerPingTask::sampleOf(const QJsonObject& status)
{
    // Servers put rules and adverts in this list too, with colors and spaces; those are no names.
    static const QRegularExpression name(QStringLiteral("^[A-Za-z0-9_]{2,16}$"));
    constexpr qsizetype most = 12;
    QStringList out;
    for (const QJsonValue& value : status.value("players").toObject().value("sample").toArray()) {
        const QJsonObject player = value.toObject();
        const QString text = player.value("name").toString();
        // "Anonymous Player" and the lines of text come with an empty id.
        static const QString nobody = QStringLiteral("00000000-0000-0000-0000-000000000000");
        if (player.value("id").toString() == nobody || !name.match(text).hasMatch() || out.contains(text))
            continue;
        out.append(text);
        if (out.size() == most)
            break;
    }
    return out;
}

void ServerPingTask::executeTask()
{
    qDebug() << "Querying status of" << QString("%1:%2").arg(m_domain).arg(m_port);

    m_work = new QObject(this);
    QTimer::singleShot(m_limitMs, m_work, [this] {
        if (!m_work)
            return;
        endWork();
        emitFailed(tr("The server did not answer."));
    });

    // Resolve the actual IP and port for the server
    auto* resolver = new McResolver(m_work, m_domain, m_port);
    connect(resolver, &McResolver::succeeded, m_work, [this](QString ip, int port) {
        qDebug().nospace().noquote() << "Resolved address for " << m_domain << ": " << ip << ":" << port;

        // Now that we have the IP and port, query the server
        auto* client = new McClient(m_work, m_domain, ip, port);

        connect(client, &McClient::succeeded, m_work, [this](QJsonObject data) {
            m_outputLatencyMs = static_cast<int>(m_pingTimer.elapsed());
            m_outputOnlinePlayers = getOnlinePlayers(data);
            m_outputMaxPlayers = Json::requireObject(data, "players")
                                     .and_then([](const QJsonObject& players) { return Json::requireInteger(players, "max"); })
                                     .value_or(-1);
            m_outputSample = sampleOf(data);
            m_outputVersion = data.value("version").toObject().value("name").toString();
            m_outputMotd = stripLegacyFormatting(flattenChatComponent(data.value("description")));
            qDebug() << "Online players:" << m_outputOnlinePlayers << "latency:" << m_outputLatencyMs << "ms";
            endWork();
            emitSucceeded();
        });
        connect(client, &McClient::failed, m_work, [this](QString error) {
            endWork();
            emitFailed(error);
        });
        m_pingTimer.start();
        client->getStatusData();
    });
    connect(resolver, &McResolver::failed, m_work, [this](QString error) {
        endWork();
        emitFailed(error);
    });
    resolver->ping();
}

bool ServerPingTask::abort()
{
    if (!isRunning())
        return false;
    endWork();
    emitAborted();
    return true;
}

void ServerPingTask::endWork()
{
    if (!m_work)
        return;
    // Later, because what ends the work is usually part of it. It says nothing more from here on.
    for (QObject* part : m_work->findChildren<QObject*>())
        part->disconnect(m_work);
    m_work->deleteLater();
    m_work = nullptr;
}
