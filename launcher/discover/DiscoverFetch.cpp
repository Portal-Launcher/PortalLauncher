// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverFetch.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QTimer>

#include <memory>

#include "Application.h"
#include "BuildConfig.h"
#include "DiscoverProjectCache.h"
#include "FileSystem.h"
#include "net/Online.h"

namespace Discovery {

namespace {

bool s_pretendOffline = false;

constexpr int LONG_MS = 4000;      // longer than an answer usually takes to begin
constexpr int GIVE_UP_MS = 20000;  // silent for this long, it is not coming

QString classify(QNetworkReply* reply, int status, int* retryAfter)
{
    if (reply->error() == QNetworkReply::NoError && ((status >= 200 && status < 300) || status == 304))
        return {};
    // GitHub says "forbidden" when the hour's questions are used up, and only its headers tell that from a real one.
    const bool usedUp = status == 403 && (reply->rawHeader("X-RateLimit-Remaining") == "0" || reply->hasRawHeader("Retry-After"));
    if (status == 429 || usedUp) {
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
    // Its own clock is in finish(): the network's cannot be told from a request stopped on purpose.
    request.setTransferTimeout(0);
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
    // Given up here, because nothing came, and not by whoever asked.
    const auto given = std::make_shared<bool>(false);
    const auto giveUp = [reply, given] {
        if (*given || reply->isFinished())
            return;
        *given = true;
        reply->abort();
    };
    auto* quiet = new QTimer(reply);
    quiet->setSingleShot(true);
    QObject::connect(quiet, &QTimer::timeout, reply, [reply, giveUp] {
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() <= 0)
            Net::Online::get()->silence(reply->url().host());
        giveUp();
    });
    QObject::connect(reply, &QNetworkReply::downloadProgress, quiet, [quiet] { quiet->start(GIVE_UP_MS); });
    quiet->start(GIVE_UP_MS);
    QTimer::singleShot(LONG_MS, reply, [reply] {
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() <= 0)
            Net::Online::get()->wonder();
    });
    // As soon as it is known that nothing gets through, nobody waits for the clock.
    QObject::connect(Net::Online::get(), &Net::Online::changed, reply, [reply, giveUp] {
        if (Net::Online::silent() && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() <= 0)
            giveUp();
    });
    QObject::connect(reply, &QNetworkReply::finished, owner, [reply, given, done = std::move(done)] {
        Reply out;
        out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        out.body = reply->readAll();
        out.problem = *given ? QStringLiteral("offline") : classify(reply, out.status, &out.retryAfter);
        out.ok = out.problem.isEmpty();
        out.text = reply->errorString();
        out.tag = reply->rawHeader("ETag");
        // A time of day rather than a number of seconds: nobody waits fifty years.
        if (const qint64 reset = reply->rawHeader("X-RateLimit-Reset").toLongLong(); reset > 1'000'000'000 && reply->rawHeader("X-RateLimit-Remaining") == "0")
            out.freeAt = reset * 1000;
        const bool aborted = reply->error() == QNetworkReply::OperationCanceledError && !*given;
        reply->deleteLater();
        // A request that was cancelled on purpose says nothing to anybody.
        if (!aborted)
            done(out);
    });
    return reply;
}

constexpr qint64 KEPT_CAP = 24LL * 1024 * 1024;
const QString ANSWER = QStringLiteral("answer");

ProjectCache lastAnswers()
{
    return ProjectCache(FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("discover"), QStringLiteral("answers")), KEPT_CAP);
}

}  // namespace

void setPretendOffline(bool on)
{
    s_pretendOffline = on;
    Net::Online::get()->pretend(on);
}

// Nobody waits for a server that cannot be reached. Asked anyway, the line is looked at once more.
bool pointless()
{
    if (s_pretendOffline)
        return true;
    if (!Net::Online::silent() || !standInBase().isEmpty())
        return false;
    Net::Online::get()->wonder();
    return true;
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
    if (pointless())
        return refuse(owner, std::move(done));
    return finish(owner, APPLICATION->network()->get(requestFor(url)), std::move(done));
}

QPointer<QNetworkReply> fetchNewer(QObject* owner, const QUrl& url, const QByteArray& tag, std::function<void(const Reply&)> done)
{
    if (pointless())
        return refuse(owner, std::move(done));
    QNetworkRequest request = requestFor(url);
    if (!tag.isEmpty())
        request.setRawHeader("If-None-Match", tag);
    // What was kept is kept by whoever asks.
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    return finish(owner, APPLICATION->network()->get(request), std::move(done));
}

QPointer<QNetworkReply> fetchKept(QObject* owner, const QUrl& url, std::function<void(const Reply&)> done)
{
    const QString key = url.toString(QUrl::FullyEncoded);
    return fetch(owner, url, [owner, key, done = std::move(done)](const Reply& reply) {
        const ProjectCache kept = lastAnswers();
        if (reply.ok) {
            static int stored = 0;
            const bool full = stored++ % 40 == 0;
            // Nobody waits for the keeping, and it does not matter who asked is gone by then.
            static_cast<void>(QtConcurrent::run([kept, key, full, body = reply.body] {
                kept.store(key, ANSWER, body);
                if (full)
                    kept.trim();
            }));
            done(reply);
            return;
        }
        // "There is no such thing" and "ask later" are answers.
        if (reply.problem != QLatin1String("offline") && reply.problem != QLatin1String("server")) {
            done(reply);
            return;
        }
        struct Found {
            QByteArray body;
            qint64 when = 0;
        };
        offThread<Found>(
            owner,
            [kept, key] {
                Found found;
                found.body = kept.read(key, ANSWER, &found.when);
                return found;
            },
            [reply, done](const Found& found) {
                Reply out = reply;
                if (!found.body.isEmpty()) {
                    out.ok = true;
                    out.problem.clear();
                    out.status = 200;
                    out.body = found.body;
                    out.savedAt = found.when;
                }
                done(out);
            });
    });
}

QPointer<QNetworkReply> fetchPost(QObject* owner, const QUrl& url, const QByteArray& json, std::function<void(const Reply&)> done)
{
    if (pointless())
        return refuse(owner, std::move(done));
    QNetworkRequest request = requestFor(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    return finish(owner, APPLICATION->network()->post(request, json), std::move(done));
}

}  // namespace Discovery
