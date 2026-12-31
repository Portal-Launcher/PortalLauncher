// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QCoreApplication>
#include <QDebug>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

#include <algorithm>
#include <array>

#include "WebAddress.h"

/// What a request says about who is asking stays with the server it was meant for. Qt follows a redirect with every
/// header the request had, wherever it leads. And it goes over a secure connection or not at all.
namespace Net {

inline bool sameOrigin(const QUrl& a, const QUrl& b)
{
    const auto port = [](const QUrl& url) { return url.port(url.scheme() == QLatin1String("https") ? 443 : 80); };
    return a.scheme() == b.scheme() && a.host().compare(b.host(), Qt::CaseInsensitive) == 0 && port(a) == port(b);
}

/// Whether the request has a header beyond the ones that only describe what is wanted: a sign-in, a key, or one
/// nobody thought of here.
inline bool saysWhoAsks(const QNetworkRequest& request)
{
    static constexpr std::array kPlain = { "user-agent",     "accept",       "accept-encoding", "accept-language", "range",     "if-range",
                                           "content-length", "content-type", "if-none-match",   "if-modified-since", "connection" };
    const auto headers = request.rawHeaderList();
    return std::ranges::any_of(headers, [](const QByteArray& header) {
        return std::ranges::none_of(kPlain, [&](const char* plain) { return header.compare(plain, Qt::CaseInsensitive) == 0; });
    });
}

/// Whether the request has a sign-in or a key in it.
inline bool carriesSignIn(const QNetworkRequest& request)
{
    return request.hasRawHeader("Authorization") || request.hasRawHeader("x-api-key") || request.hasRawHeader("Cookie");
}

/// Whether nobody on the way can read what is sent there: an encrypted connection, or this computer itself, where a
/// service is tried out.
inline bool safeForSignIn(const QUrl& url)
{
    if (url.scheme() == QLatin1String("https") || url.scheme() == QLatin1String("wss"))
        return true;
    const QString host = url.host();
    return (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("ws")) &&
           (host == QLatin1String("127.0.0.1") || host == QLatin1String("::1") || host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0);
}

/// The proxy the settings ask for (ProxyType and the ones beside it). DefaultProxy: the one the system has. One set up
/// by hand that has no address yet is none at all.
inline QNetworkProxy proxyFor(const QString& type, const QString& address, int port, const QString& user, const QString& password)
{
    const bool socks = type == QLatin1String("SOCKS5");
    if (socks || type == QLatin1String("HTTP")) {
        const QString host = address.trimmed();
        if (!host.isEmpty())
            return QNetworkProxy(socks ? QNetworkProxy::Socks5Proxy : QNetworkProxy::HttpProxy, host, static_cast<quint16>(port), user, password);
        return QNetworkProxy(QNetworkProxy::NoProxy);
    }
    return QNetworkProxy(type == QLatin1String("None") ? QNetworkProxy::NoProxy : QNetworkProxy::DefaultProxy);
}

/// The answer to a request that was not sent. It fails the way any other does, and its text says why.
class NotSentReply : public QNetworkReply {
   public:
    NotSentReply(QNetworkAccessManager::Operation op, const QNetworkRequest& request, const QString& why, QObject* parent) : QNetworkReply(parent)
    {
        setOperation(op);
        setRequest(request);
        setUrl(request.url());
        open(QIODevice::ReadOnly);
        setError(ProtocolFailure, why);
        // Nobody listens yet: the one who asked gets this object first.
        QMetaObject::invokeMethod(
            this,
            [this] {
                setFinished(true);
                emit errorOccurred(error());
                emit finished();
            },
            Qt::QueuedConnection);
    }
    void abort() override {}

   protected:
    qint64 readData(char*, qint64) override { return -1; }
};

/// The launcher's own: only the web is asked for anything, a request that says who asks follows redirects on the same
/// server only, and a sign-in is not sent in the open.
class NetworkAccess : public QNetworkAccessManager {
   public:
    using QNetworkAccessManager::QNetworkAccessManager;

   protected:
    QNetworkReply* createRequest(Operation op, const QNetworkRequest& original, QIODevice* data) override
    {
        // Qt would open a file as well, also one on somebody else's computer, and an address can come from a pack.
        if (!isWebAddress(original.url())) {
            qWarning() << "Not fetching an address that is not on the web:" << original.url().scheme();
            return new NotSentReply(op, original, QCoreApplication::translate("Net::NetworkAccess", "This address does not lead to the web, so nothing was fetched."), this);
        }
        if (carriesSignIn(original) && !safeForSignIn(original.url())) {
            const QString host = original.url().host();
            qWarning() << "Not sending a sign-in without a secure connection to" << host;
            return new NotSentReply(op, original,
                                    QCoreApplication::translate("Net::NetworkAccess", "%1 has no secure connection, so your sign-in was not sent there.").arg(host),
                                    this);
        }
        QNetworkRequest request(original);
        const QVariant policy = request.attribute(QNetworkRequest::RedirectPolicyAttribute);
        if (saysWhoAsks(request) && (!policy.isValid() || policy.toInt() != QNetworkRequest::ManualRedirectPolicy))
            request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
        return QNetworkAccessManager::createRequest(op, request, data);
    }
};

}  // namespace Net
