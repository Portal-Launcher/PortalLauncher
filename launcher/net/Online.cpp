// SPDX-License-Identifier: GPL-3.0-only
#include "Online.h"

#include <QCoreApplication>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkInformation>
#include <QNetworkReply>
#include <QPointer>
#include <QThread>

#include "Application.h"

namespace Net {

namespace {

LineSense::System heardFrom(QNetworkInformation::Reachability reachability)
{
    switch (reachability) {
        case QNetworkInformation::Reachability::Disconnected:
            return LineSense::System::Unplugged;
        case QNetworkInformation::Reachability::Local:
        case QNetworkInformation::Reachability::Site:
            return LineSense::System::Local;
        case QNetworkInformation::Reachability::Online:
            return LineSense::System::Online;
        case QNetworkInformation::Reachability::Unknown:
            break;
    }
    return LineSense::System::Unknown;
}

bool onThisPc(const QString& host)
{
    return host == QLatin1String("localhost") || QHostAddress(host).isLoopback();
}

}  // namespace

Online* Online::get()
{
    static QPointer<Online> one;
    if (!one)
        one = new Online(QCoreApplication::instance());
    return one;
}

bool Online::unplugged()
{
    // Asked from a worker thread, the answer is "try it": the system is only listened to on the main one.
    if (QThread::currentThread() != QCoreApplication::instance()->thread())
        return false;
    return get()->m_sense.unplugged();
}

Online::Online(QObject* parent) : QObject(parent)
{
    listenToSystem();
    auto* app = APPLICATION_DYN;
    if (QNetworkAccessManager* network = app ? app->network() : nullptr)
        connect(network, &QNetworkAccessManager::finished, this, &Online::answered);
    weigh();
}

void Online::listenToSystem()
{
    if (!QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Reachability))
        return;
    QNetworkInformation* system = QNetworkInformation::instance();
    m_sense.system = heardFrom(system->reachability());
    connect(system, &QNetworkInformation::reachabilityChanged, this, [this](QNetworkInformation::Reachability reachability) {
        m_sense.system = heardFrom(reachability);
        // What failed before the line changed says nothing about the line as it is now.
        m_sense.missed.clear();
        weigh();
    });
}

void Online::answered(QNetworkReply* reply)
{
    const QString host = reply->url().host();
    if (host.isEmpty() || onThisPc(host) || reply->attribute(QNetworkRequest::SourceIsFromCacheAttribute).toBool())
        return;
    if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() > 0) {
        // Any answer at all, an error page too, came through the line.
        m_sense.missed.clear();
    } else {
        switch (reply->error()) {
            case QNetworkReply::HostNotFoundError:
            case QNetworkReply::TimeoutError:
            case QNetworkReply::TemporaryNetworkFailureError:
            case QNetworkReply::NetworkSessionFailedError:
            case QNetworkReply::UnknownNetworkError:
            case QNetworkReply::SslHandshakeFailedError:
            case QNetworkReply::ConnectionRefusedError:
            case QNetworkReply::ProxyConnectionRefusedError:
            case QNetworkReply::ProxyNotFoundError:
            case QNetworkReply::ProxyTimeoutError:
                m_sense.missed.insert(host);
                break;
            default:
                // Stopped on purpose, or cut off after it had begun.
                return;
        }
    }
    weigh();
}

void Online::weigh()
{
    const bool wasOffline = m_offline;
    const bool offline = m_sense.offline();
    const bool troubled = m_sense.troubled();
    if (offline == m_offline && troubled == m_troubled)
        return;
    m_offline = offline;
    m_troubled = troubled;
    emit changed();
    if (wasOffline && !m_offline)
        emit cameBack();
}

}  // namespace Net
