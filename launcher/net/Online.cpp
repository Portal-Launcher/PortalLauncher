// SPDX-License-Identifier: GPL-3.0-only
#include "Online.h"

#include <QCoreApplication>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkInformation>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <array>
#include <utility>

#include "Application.h"
#include "BuildConfig.h"

namespace Net {

namespace {

// While nothing answers: how long until the next hello. Someone who walks back into the Wi-Fi does not wait long, and
// a night without a connection is not a night of asking.
constexpr std::array AGAIN_S{ 5, 10, 20, 30, 60 };
// One server that is down all day does not have the others asked all day.
constexpr int DOUBT_MS = 15 * 1000;
// What was found out this long ago still holds.
constexpr int FRESH_MS = 8 * 1000;
// A moment after the window is up.
constexpr int LISTEN_MS = 400;
// Who a game is signed in with.
const QString MINECRAFT = QStringLiteral("https://api.minecraftservices.com/");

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

bool Online::silent()
{
    if (QThread::currentThread() != QCoreApplication::instance()->thread())
        return false;
    const Online* line = get();
    return line->m_offline || line->m_troubled;
}

Online::Online(QObject* parent) : QObject(parent)
{
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, [this] { ask(); });
    // Nothing is asked while a game runs; once it is over the line is looked at right away.
    if (auto* running = APPLICATION_DYN)
        connect(running, &Application::updateAllowedChanged, this, [this](bool idle) {
            if (idle && !m_sense.unplugged() && (m_sense.silent() || !m_sense.missed.isEmpty()))
                wonder();
        });
    // The system takes its time to say the first word, longer than the window takes to be drawn. Nothing is known until
    // then, which counts as connected.
    QTimer::singleShot(LISTEN_MS, this, &Online::listen);
    auto* app = APPLICATION_DYN;
    if (QNetworkAccessManager* network = app ? app->network() : nullptr)
        connect(network, &QNetworkAccessManager::finished, this, &Online::answered);
    weigh();
}

void Online::listen()
{
    if (std::exchange(m_listening, true))
        return;
    // One that also knows about sign-in pages, where the system has it.
    if (!QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Reachability | QNetworkInformation::Feature::CaptivePortal)
        && !QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Reachability))
        return;
    QNetworkInformation* system = QNetworkInformation::instance();
    if (system->supports(QNetworkInformation::Feature::CaptivePortal)) {
        m_sense.signInPage = !m_pretend && system->isBehindCaptivePortal();
        connect(system, &QNetworkInformation::isBehindCaptivePortalChanged, this, [this](bool behind) {
            m_sense.signInPage = behind && !m_pretend;
            weigh();
            if (!behind)
                wonder();
        });
    }
    if (!m_pretend)
        m_sense.system = heardFrom(system->reachability());
    connect(system, &QNetworkInformation::reachabilityChanged, this, [this](QNetworkInformation::Reachability reachability) {
        if (m_pretend)
            return;
        m_sense.system = heardFrom(reachability);
        // What failed before the line changed says nothing about the line as it is now.
        m_sense.missed.clear();
        m_sense.deaf = false;
        weigh();
    });
    weigh();
}

void Online::answered(QNetworkReply* reply)
{
    const QString host = reply->url().host();
    if (m_pretend || host.isEmpty() || onThisPc(host) || reply->attribute(QNetworkRequest::SourceIsFromCacheAttribute).toBool())
        return;
    if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() > 0) {
        // Any answer at all, an error page too, came through the line. Without encryption it may as well be from the
        // hotel's own page, which answers for everybody.
        if (reply->url().scheme() != QLatin1String("https"))
            return;
        m_heard = true;
        m_sense.deaf = false;
        m_sense.missed.clear();
        m_sense.signInPage = false;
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

void Online::silence(const QString& host)
{
    if (m_pretend || host.isEmpty() || onThisPc(host))
        return;
    m_sense.missed.insert(host);
    weigh();
}

void Online::wonder()
{
    if (m_asking > 0 || m_pretend || m_sense.unplugged())
        return;
    m_round = 0;
    m_again.stop();
    ask(true);
}

bool Online::worthAsking() const
{
    return m_sense.silent() && !m_sense.unplugged() && !m_pretend && (m_asking > 0 || !m_asked.isValid() || m_asked.elapsed() > FRESH_MS);
}

// Nothing is asked beside a game, unless somebody waits for the answer.
void Online::ask(bool waitedFor)
{
    auto* app = APPLICATION_DYN;
    QNetworkAccessManager* network = app ? app->network() : nullptr;
    if (!network || m_asking > 0 || m_pretend || m_sense.unplugged() || (!waitedFor && !app->updatesAreAllowed()))
        return;
    m_asked.start();
    m_heard = false;
    for (const QString& address : { BuildConfig.META_URL, BuildConfig.MODRINTH_PROD_URL, MINECRAFT }) {
        const QUrl url(address);
        if (url.scheme() != QLatin1String("https"))
            continue;
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, app->getUserAgent().toUtf8());
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
        // Straight back with whatever it says: where a sign-in page would send it is not the point.
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        QNetworkReply* reply = network->head(request);
        m_asking++;
        QTimer::singleShot(HELLO_MS, reply, [this, reply] {
            silence(reply->url().host());
            reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            reply->deleteLater();
            m_asking--;
            // Its own turn, so that what it says about the line has been heard first.
            if (m_asking == 0)
                QTimer::singleShot(0, this, &Online::askedAll);
        });
    }
}

void Online::askedAll()
{
    if (m_asking > 0 || m_pretend)
        return;
    m_sense.deaf = !m_heard;
    weigh();
    emit asked();
    askLater();
}

void Online::askLater()
{
    if (!m_sense.silent() || m_sense.unplugged() || m_asking > 0 || m_again.isActive())
        return;
    m_again.start(AGAIN_S.at(static_cast<size_t>(m_round)) * 1000);
    m_round = std::min(m_round + 1, static_cast<int>(AGAIN_S.size()) - 1);
}

void Online::pretend(bool unplugged)
{
    if (m_pretend == unplugged)
        return;
    m_pretend = unplugged;
    m_sense = {};
    const QNetworkInformation* system = QNetworkInformation::instance();
    m_sense.system = unplugged ? LineSense::System::Unplugged : system ? heardFrom(system->reachability()) : LineSense::System::Unknown;
    m_sense.signInPage = !unplugged && system && system->supports(QNetworkInformation::Feature::CaptivePortal) && system->isBehindCaptivePortal();
    weigh();
}

void Online::weigh()
{
    // One server that does not answer may be its own trouble. The others know.
    if (!m_sense.missed.isEmpty() && !m_sense.silent() && m_asking == 0 && !m_again.isActive() && (!m_asked.isValid() || m_asked.elapsed() > DOUBT_MS))
        ask();
    const bool wasSilent = m_offline || m_troubled;
    const bool offline = m_sense.offline();
    const bool troubled = m_sense.troubled();
    if (offline == m_offline && troubled == m_troubled)
        return;
    m_offline = offline;
    m_troubled = troubled;
    emit changed();
    if (offline || troubled) {
        if (!m_again.isActive()) {
            m_round = 0;
            askLater();
        }
        return;
    }
    m_again.stop();
    if (wasSilent)
        emit cameBack();
}

}  // namespace Net
