// SPDX-License-Identifier: GPL-3.0-only
#include "LineCheck.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkRequest>
#include <QTimeZone>

#include <algorithm>
#include <cstdlib>

#include "Application.h"
#include "BuildConfig.h"
#include "net/Online.h"
#include "settings/SettingsObject.h"

namespace Net {

namespace {

constexpr int PATIENCE_MS = 8000;
// Certificates are good for months; a clock this far off is what breaks them.
constexpr qint64 CLOCK_OFF_S = qint64{ 24 } * 3600;
// A page that is always the same four words, kept up for exactly this. Asked over plain http, since a network
// that wants a sign-in first can only answer in place of a page that is not encrypted.
const QString PLAIN_PAGE = QStringLiteral("http://www.msftconnecttest.com/connecttest.txt");
const QByteArray PLAIN_TEXT = QByteArrayLiteral("Microsoft Connect Test");

// How far this PC's clock is from the one in the answer.
qint64 clockOffBy(const QNetworkReply* reply)
{
    const QDateTime there = QLocale::c().toDateTime(QString::fromLatin1(reply->rawHeader("Date")).trimmed(), QStringLiteral("ddd, dd MMM yyyy HH:mm:ss 'GMT'"));
    if (!there.isValid())
        return 0;
    return QDateTime(there.date(), there.time(), QTimeZone::UTC).secsTo(QDateTime::currentDateTimeUtc());
}

}  // namespace

LineAnswer::How howItWent(QNetworkReply::NetworkError error, int status)
{
    using How = LineAnswer::How;
    // "Not found" and "not allowed" are answers too: the server is there.
    if (status > 0 && error != QNetworkReply::ProxyAuthenticationRequiredError)
        return How::Works;
    switch (error) {
        case QNetworkReply::HostNotFoundError:
            return How::NoName;
        case QNetworkReply::ConnectionRefusedError:
            return How::Refused;
        case QNetworkReply::SslHandshakeFailedError:
            return How::NotSecure;
        case QNetworkReply::ProxyConnectionRefusedError:
        case QNetworkReply::ProxyConnectionClosedError:
        case QNetworkReply::ProxyNotFoundError:
        case QNetworkReply::ProxyTimeoutError:
        case QNetworkReply::ProxyAuthenticationRequiredError:
        case QNetworkReply::UnknownProxyError:
            return How::Proxy;
        default:
            return How::Silent;
    }
}

QStringList LineFindings::failing() const
{
    QStringList names;
    for (const LineAnswer& answer : answers) {
        if (answer.how != LineAnswer::How::Works)
            names.append(answer.name);
    }
    return names;
}

LineFindings::Verdict LineFindings::verdict() const
{
    const auto count = [this](LineAnswer::How how) {
        return std::count_if(answers.cbegin(), answers.cend(), [how](const LineAnswer& answer) { return answer.how == how; });
    };
    const auto works = count(LineAnswer::How::Works);
    if (works == answers.size())
        return Verdict::Fine;
    if (works == 0 && unplugged)
        return Verdict::NoNetwork;
    if (works == 0 && otherPage)
        return Verdict::SignInPage;
    if (count(LineAnswer::How::Proxy) > 0)
        return Verdict::ProxyBroken;
    if (count(LineAnswer::How::NotSecure) > works)
        return std::llabs(clockOff) > CLOCK_OFF_S ? Verdict::ClockWrong : Verdict::NotSecure;
    if (works > 0)
        return Verdict::SomeDown;
    // Behind a proxy it is the proxy that looks names up, so a name not found says nothing about this PC's DNS.
    if (!behindProxy && count(LineAnswer::How::NoName) == answers.size())
        return Verdict::NoNames;
    return Verdict::Nothing;
}

QList<LineAnswer> LineCheck::services()
{
    QUrl versions(APPLICATION->settings()->get("MetaURLOverride").toString());
    if (versions.host().isEmpty())
        versions = QUrl(BuildConfig.META_URL);
    return {
        { .name = tr("Minecraft's files"), .url = QUrl(QStringLiteral("https://piston-meta.mojang.com/")) },
        { .name = tr("Minecraft sign-in"), .url = QUrl(QStringLiteral("https://api.minecraftservices.com/")) },
        { .name = tr("Version lists"), .url = versions },
        { .name = QStringLiteral("Modrinth"), .url = QUrl(QStringLiteral("https://api.modrinth.com/")) },
        { .name = QStringLiteral("CurseForge"), .url = QUrl(QStringLiteral("https://api.curseforge.com/")) },
    };
}

LineCheck::LineCheck(QObject* parent) : QObject(parent) {}

LineCheck::~LineCheck()
{
    // The replies go with the manager; none of them may report to an object that is half gone.
    ++m_run;
    m_network.reset();
}

void LineCheck::stop()
{
    if (!running())
        return;
    ++m_run;
    m_left = 0;
    m_network.reset();
    m_found = {};
    emit changed();
}

void LineCheck::start()
{
    if (running())
        return;
    const int run = ++m_run;
    m_found = {};
    m_found.answers = services();
    m_found.unplugged = Online::unplugged();
    m_network = std::make_unique<QNetworkAccessManager>();
    m_network->setProxy(APPLICATION->network()->proxy());
    const QList<QNetworkProxy> proxies = QNetworkProxyFactory::proxyForQuery(QNetworkProxyQuery(m_found.answers.constFirst().url));
    m_found.behindProxy = !proxies.isEmpty() && proxies.constFirst().type() != QNetworkProxy::NoProxy;
    m_left = static_cast<int>(m_found.answers.size()) + 1;

    const auto requestFor = [](const QUrl& url) {
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent().toUtf8());
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        request.setTransferTimeout(PATIENCE_MS);
        return request;
    };

    QNetworkReply* plain = m_network->get(requestFor(QUrl(PLAIN_PAGE)));
    connect(plain, &QNetworkReply::finished, this, [this, plain, run] {
        if (run != m_run)
            return;
        if (plain->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() > 0) {
            m_found.otherPage = plain->readAll().trimmed() != PLAIN_TEXT;
            m_found.clockOff = clockOffBy(plain);
        }
        one();
    });
    for (qsizetype i = 0; i < m_found.answers.size(); i++) {
        QElapsedTimer clock;
        clock.start();
        QNetworkReply* reply = m_network->head(requestFor(m_found.answers.at(i).url));
        connect(reply, &QNetworkReply::finished, this, [this, reply, run, i, clock] {
            if (run != m_run)
                return;
            LineAnswer& answer = m_found.answers[i];
            answer.how = howItWent(reply->error(), reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt());
            answer.ms = static_cast<int>(clock.elapsed());
            one();
        });
    }
    emit changed();
}

void LineCheck::one()
{
    m_left--;
    emit changed();
    if (m_left > 0)
        return;
    // Not from inside one of its own replies.
    m_network.release()->deleteLater();
    emit finished();
}

}  // namespace Net
