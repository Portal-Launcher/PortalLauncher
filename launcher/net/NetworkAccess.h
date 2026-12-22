// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QUrl>

#include <algorithm>
#include <array>

/// What a request says about who is asking stays with the server it was meant for. Qt follows a redirect with every
/// header the request had, wherever it leads.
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

/// The launcher's own: such a request follows redirects on the same server only.
class NetworkAccess : public QNetworkAccessManager {
   public:
    using QNetworkAccessManager::QNetworkAccessManager;

   protected:
    QNetworkReply* createRequest(Operation op, const QNetworkRequest& original, QIODevice* data) override
    {
        QNetworkRequest request(original);
        const QVariant policy = request.attribute(QNetworkRequest::RedirectPolicyAttribute);
        if (saysWhoAsks(request) && (!policy.isValid() || policy.toInt() != QNetworkRequest::ManualRedirectPolicy))
            request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
        return QNetworkAccessManager::createRequest(op, request, data);
    }
};

}  // namespace Net
