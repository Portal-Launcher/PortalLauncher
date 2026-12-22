// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverFetch.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkRequest>

#include "Application.h"
#include "BuildConfig.h"

namespace Discovery {

namespace {

bool s_pretendOffline = false;

QString classify(QNetworkReply* reply, int status, int* retryAfter)
{
    if (reply->error() == QNetworkReply::NoError && status >= 200 && status < 300)
        return {};
    if (status == 429) {
        int seconds = reply->rawHeader("Retry-After").toInt();
        if (seconds <= 0)
            seconds = reply->rawHeader("X-Ratelimit-Reset").toInt();
        *retryAfter = seconds > 0 ? std::min(seconds, 120) : 15;
        return QStringLiteral("rateLimited");
    }
    if (status == 404)
        return QStringLiteral("notFound");
    if (status >= 500)
        return QStringLiteral("server");
    switch (reply->error()) {
        case QNetworkReply::HostNotFoundError:
        case QNetworkReply::ConnectionRefusedError:
        case QNetworkReply::RemoteHostClosedError:
        case QNetworkReply::TimeoutError:
        case QNetworkReply::TemporaryNetworkFailureError:
        case QNetworkReply::NetworkSessionFailedError:
        case QNetworkReply::UnknownNetworkError:
        case QNetworkReply::ProxyConnectionRefusedError:
        case QNetworkReply::ProxyConnectionClosedError:
        case QNetworkReply::ProxyNotFoundError:
        case QNetworkReply::ProxyTimeoutError:
        case QNetworkReply::SslHandshakeFailedError:
            return QStringLiteral("offline");
        default:
            break;
    }
    return QStringLiteral("failed");
}

QNetworkRequest requestFor(const QUrl& url)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent().toUtf8());
    request.setRawHeader("Accept", "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(20000);
    const QString host = url.host();
    if (host == QUrl(BuildConfig.FLAME_BASE_URL).host()) {
        request.setRawHeader("x-api-key", APPLICATION->getFlameAPIKey().toUtf8());
    } else if (host == QUrl(BuildConfig.MODRINTH_PROD_URL).host()) {
        const QString token = APPLICATION->getModrinthAPIToken();
        if (!token.isNull())
            request.setRawHeader("Authorization", token.toUtf8());
    }
    return request;
}

// Answers a turn later with "offline", like a request that found no network.
QPointer<QNetworkReply> refuse(QObject* owner, std::function<void(const Reply&)> done)
{
    QMetaObject::invokeMethod(
        owner,
        [done = std::move(done)] {
            Reply out;
            out.problem = QStringLiteral("offline");
            done(out);
        },
        Qt::QueuedConnection);
    return nullptr;
}

QPointer<QNetworkReply> finish(QObject* owner, QNetworkReply* reply, std::function<void(const Reply&)> done)
{
    QObject::connect(reply, &QNetworkReply::finished, owner, [reply, done = std::move(done)] {
        Reply out;
        out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        out.body = reply->readAll();
        out.problem = classify(reply, out.status, &out.retryAfter);
        out.ok = out.problem.isEmpty();
        out.text = reply->errorString();
        const bool aborted = reply->error() == QNetworkReply::OperationCanceledError;
        reply->deleteLater();
        // A request that was cancelled on purpose says nothing to anybody.
        if (!aborted)
            done(out);
    });
    return reply;
}

}  // namespace

void setPretendOffline(bool on)
{
    s_pretendOffline = on;
}

bool pretendOffline()
{
    return s_pretendOffline;
}

// A scripted run can point both sites at a local stand-in (tools\dev\content-standin.py),
// so a hidden test never asks the real services for anything. Other builds never look.
QString standInBase()
{
#ifdef LAUNCHER_UI_DRIVER
    static const QString base = qEnvironmentVariableIsEmpty("PORTAL_UI_SCRIPT") ? QString() : qEnvironmentVariable("PORTAL_CONTENT_STANDIN");
    return base;
#else
    return {};
#endif
}

QString idList(const QStringList& ids)
{
    QJsonArray array;
    for (const QString& id : ids)
        array.append(id);
    return QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact))));
}

QString modrinthBase()
{
    const QString local = standInBase();
    return local.isEmpty() ? BuildConfig.MODRINTH_PROD_URL : local + QStringLiteral("/modrinth/v2");
}

QString curseforgeBase()
{
    const QString local = standInBase();
    return local.isEmpty() ? BuildConfig.FLAME_BASE_URL : local + QStringLiteral("/curseforge/v1");
}

QString apiBase(const QString& source)
{
    return source == QLatin1String("curseforge") ? curseforgeBase() : modrinthBase();
}

QPointer<QNetworkReply> fetch(QObject* owner, const QUrl& url, std::function<void(const Reply&)> done)
{
    if (s_pretendOffline)
        return refuse(owner, std::move(done));
    return finish(owner, APPLICATION->network()->get(requestFor(url)), std::move(done));
}

QPointer<QNetworkReply> fetchPost(QObject* owner, const QUrl& url, const QByteArray& json, std::function<void(const Reply&)> done)
{
    if (s_pretendOffline)
        return refuse(owner, std::move(done));
    QNetworkRequest request = requestFor(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    return finish(owner, APPLICATION->network()->post(request, json), std::move(done));
}

}  // namespace Discovery
