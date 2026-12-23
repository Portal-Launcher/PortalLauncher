// SPDX-License-Identifier: GPL-3.0-only
#include "ModrinthSharedApi.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QtConcurrent>

#include <utility>

#include "Application.h"
#include "BuildConfig.h"
#include "modplatform/helpers/HashUtils.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"

namespace ModrinthShared {

QString serviceBaseUrl()
{
    return QStringLiteral("https://shared-instances.modrinth.com/v1");
}

QString siteUrl()
{
    return QStringLiteral("https://modrinth.com");
}

static QString apiBase()
{
    return BuildConfig.MODRINTH_PROD_URL;  // https://api.modrinth.com/v2
}

// ---------------------------------------------------------------------------
// Session storage

static QVariant settingGet(const QString& key, const QVariant& def = QVariant(QString()))
{
    return APPLICATION->settings()->getOrRegisterSetting(key, def)->get();
}

static void settingSet(const QString& key, const QVariant& value)
{
    APPLICATION->settings()->getOrRegisterSetting(key, QVariant(QString()))->set(value);
}

SessionNotifier* SessionNotifier::get()
{
    static SessionNotifier* instance = new SessionNotifier();
    if (!instance->parent() && qApp)
        instance->setParent(qApp);
    return instance;
}

QString token()
{
    return settingGet("ModrinthToken").toString();
}

bool isSignedIn()
{
    return !token().isEmpty() && !userId().isEmpty();
}

bool tokenIsSession()
{
    return !settingGet("ModrinthShareTokenIsSession").toString().isEmpty();
}

QString userId()
{
    return settingGet("ModrinthShareUserId").toString();
}

QString username()
{
    return settingGet("ModrinthShareUsername").toString();
}

namespace {

struct Renewal {
    struct Waiting {
        QPointer<QObject> ctx;
        bool bound = false;
        Callback cb;
    };
    QList<Waiting> waiting;
    bool running = false;
    qint64 renewedAt = 0;
    // 401s since then: answers to what was asked with the old token, or a new token that is no good either.
    int refusedSince = 0;
    // The last one that ended, and what came in its place.
    QString ended;
    QString successor;
};
Renewal g_renewal;

}  // namespace

void storeSession(const QString& tok, const QString& uid, const QString& uname, bool isSession)
{
    // Signed out while it was being renewed, and back in with Undo: the one that was put away has ended.
    const bool renewed = isSession && !tok.isEmpty() && tok == g_renewal.ended;
    settingSet("ModrinthToken", renewed ? g_renewal.successor : tok);
    settingSet("ModrinthShareUserId", uid);
    settingSet("ModrinthShareUsername", uname);
    settingSet("ModrinthShareTokenIsSession", isSession ? "true" : "");
    settingSet("ModrinthShareRefreshAfter",
               isSession ? QString::number(QDateTime::currentSecsSinceEpoch() + 7 * 24 * 3600) : QString());
    g_renewal.renewedAt = 0;
    g_renewal.refusedSince = 0;
    emit SessionNotifier::get()->sessionChanged();
}

void clearSession()
{
    // What was just renewed says nothing about whoever signs in next.
    g_renewal.renewedAt = 0;
    g_renewal.refusedSince = 0;
    settingSet("ModrinthToken", QString());
    settingSet("ModrinthShareUserId", QString());
    settingSet("ModrinthShareUsername", QString());
    settingSet("ModrinthShareTokenIsSession", QString());
    settingSet("ModrinthShareRefreshAfter", QString());
    emit SessionNotifier::get()->sessionChanged();
}

void refreshSessionIfNeeded(QObject* ctx, std::function<void()> then)
{
    const qint64 after = settingGet("ModrinthShareRefreshAfter").toString().toLongLong();
    const bool old = tokenIsSession() && !token().isEmpty() && (after == 0 || QDateTime::currentSecsSinceEpoch() >= after);
    if (!old && !g_renewal.running) {
        if (then)
            then();
        return;
    }
    refreshSession(ctx, [then = std::move(then)](const Response&) {
        if (then)
            then();
    });
}

void refreshSession(QObject* ctx, Callback cb)
{
    g_renewal.waiting.append({ ctx, ctx != nullptr, std::move(cb) });
    if (std::exchange(g_renewal.running, true))
        return;
    // Asked for the launcher, not for `ctx`: the old token is gone once this is answered, so the answer has to
    // be kept even when whoever asked is not there any more.
    const QString old = token();
    request(nullptr, "POST", QUrl(apiBase() + "/session/refresh"), QByteArray(), QByteArray(), Auth::Labrinth, [old](const Response& res) {
        g_renewal.running = false;
        const QString fresh = res.ok && res.json.isObject() ? res.json.object().value("session").toString() : QString();
        if (!fresh.isEmpty()) {
            g_renewal.ended = old;
            g_renewal.successor = fresh;
        }
        // Signed out, or in as somebody else, meanwhile: this answer is about nobody.
        if (!fresh.isEmpty() && token() == old) {
            settingSet("ModrinthToken", fresh);
            settingSet("ModrinthShareRefreshAfter", QString::number(QDateTime::currentSecsSinceEpoch() + 7 * 24 * 3600));
            g_renewal.renewedAt = QDateTime::currentSecsSinceEpoch();
            g_renewal.refusedSince = 0;
        }
        Response said = res;
        // Refused for a sign-in that is not the one here any more. That says nothing about the one that is.
        if (!res.ok && token() != old) {
            said.ok = !token().isEmpty();
            said.status = 0;
        }
        for (const auto& one : std::exchange(g_renewal.waiting, {})) {
            if (one.cb && (!one.bound || one.ctx))
                one.cb(said);
        }
    });
}

void sessionRefused(QObject* ctx, std::function<void(Session)> then)
{
    if (!tokenIsSession()) {
        then(Session::Over);
        return;
    }
    if (!g_renewal.running && QDateTime::currentSecsSinceEpoch() - g_renewal.renewedAt < 60) {
        // More than a few of these are not stragglers: the new one is refused as well.
        then(++g_renewal.refusedSince <= 6 ? Session::Usable : Session::Over);
        return;
    }
    refreshSession(ctx, [then = std::move(then)](const Response& res) {
        then(res.ok ? Session::Usable : res.status == 401 || res.status == 403 ? Session::Over : Session::Unknown);
    });
}

// ---------------------------------------------------------------------------
// Generic request plumbing

// What a person is told. What exactly was asked and answered is for the log.
static QString plainError(const QByteArray& verb, const QUrl& url, int status, const QString& detail)
{
    qWarning().noquote() << verb << url.path() << "failed, HTTP" << status << detail;
    const auto text = [](const char* words) { return QCoreApplication::translate("ModrinthShared", words); };
    if (status == 0)
        return text(QT_TRANSLATE_NOOP("ModrinthShared", "Modrinth could not be reached. Check your connection."));
    if (status == 401)
        return text(QT_TRANSLATE_NOOP("ModrinthShared", "Your Modrinth sign-in has run out. Sign in again on the Friends page."));
    if (status == 404 || status == 410)
        return text(QT_TRANSLATE_NOOP("ModrinthShared", "Modrinth does not have that any more."));
    if (status == 429)
        return text(QT_TRANSLATE_NOOP("ModrinthShared", "Modrinth is getting too many requests right now. Try again in a minute."));
    if (status >= 500)
        return text(QT_TRANSLATE_NOOP("ModrinthShared", "Modrinth has a problem of its own right now. Try again in a few minutes."));
    return detail.isEmpty() ? text(QT_TRANSLATE_NOOP("ModrinthShared", "Modrinth did not accept that.")) : text(QT_TRANSLATE_NOOP("ModrinthShared", "Modrinth did not accept that: %1")).arg(detail);
}

/** The session token must never travel to a host we do not control. */
static bool isAuthorizedHost(const QUrl& url)
{
    const QString host = url.host().toLower();
    return host == QUrl(apiBase()).host().toLower() || host == QUrl(serviceBaseUrl()).host().toLower();
}

void request(QObject* ctx,
             const QByteArray& verb,
             const QUrl& url,
             const QByteArray& contentType,
             const QByteArray& body,
             Auth auth,
             Callback cb,
             const QList<QPair<QByteArray, QByteArray>>& extraHeaders)
{
    if (auth != Auth::None && !isAuthorizedHost(url)) {
        Response bad;
        bad.error = QCoreApplication::translate("ModrinthShared", "Refusing to send credentials to %1").arg(url.host());
        if (cb)
            QMetaObject::invokeMethod(ctx ? ctx : qApp, [cb, bad]() { cb(bad); }, Qt::QueuedConnection);
        return;
    }

    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent().toUtf8());
    if (!contentType.isEmpty())
        req.setHeader(QNetworkRequest::ContentTypeHeader, contentType);
    switch (auth) {
        case Auth::None:
            break;
        case Auth::Labrinth:
            req.setRawHeader("Authorization", token().toUtf8());
            break;
        case Auth::ServiceBearer:
            req.setRawHeader("Authorization", "Bearer " + token().toUtf8());
            break;
    }
    for (const auto& header : extraHeaders)
        req.setRawHeader(header.first, header.second);
    // How long nothing may arrive. A question is answered in seconds or not at all; an upload is worth waiting for.
    req.setTransferTimeout(body.size() > 64 * 1024 ? 5 * 60 * 1000 : 30 * 1000);

    QNetworkReply* reply = APPLICATION->network()->sendCustomRequest(req, verb, body);
    // Always reap the reply, even if the context object dies before it lands.
    QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    QPointer<QObject> guard(ctx);
    QObject::connect(reply, &QNetworkReply::finished, ctx ? ctx : reply, [reply, guard, ctx, cb, verb, url]() {
        if (ctx && guard.isNull())
            return;

        Response out;
        out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();
        out.body = data;
        if (!data.isEmpty()) {
            QJsonParseError parseError{};
            auto doc = QJsonDocument::fromJson(data, &parseError);
            if (parseError.error == QJsonParseError::NoError)
                out.json = doc;
        }
        out.ok = (reply->error() == QNetworkReply::NoError) && out.status >= 200 && out.status < 300;
        if (!out.ok) {
            QString detail;
            if (out.json.isObject()) {
                auto obj = out.json.object();
                detail = obj.value("description").toString();
                if (detail.isEmpty())
                    detail = obj.value("error").toString();
            }
            if (detail.isEmpty() && !data.isEmpty())
                detail = QString::fromUtf8(data.left(200));
            if (detail.isEmpty())
                detail = reply->errorString();
            out.error = plainError(verb, url, out.status, detail);
        }
        if (cb)
            cb(out);
    });
}

void sendJson(QObject* ctx, const QByteArray& verb, const QUrl& url, const QJsonObject& payload, Auth auth, Callback cb)
{
    request(ctx, verb, url, "application/json", QJsonDocument(payload).toJson(QJsonDocument::Compact), auth, std::move(cb));
}

void getJson(QObject* ctx, const QUrl& url, Auth auth, Callback cb)
{
    request(ctx, "GET", url, QByteArray(), QByteArray(), auth, std::move(cb));
}

static QUrl serviceUrl(const QString& path)
{
    return QUrl(serviceBaseUrl() + path);
}

static QString idsQuery(const QStringList& ids)
{
    QJsonArray arr;
    for (const auto& id : ids)
        arr.append(id);
    return QString::fromUtf8(QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact))));
}

// ---------------------------------------------------------------------------
// Main API (labrinth)

void validateToken(QObject* ctx, const QString& explicitToken, Callback cb)
{
    QNetworkRequest req(QUrl(apiBase() + "/user"));
    req.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent().toUtf8());
    req.setRawHeader("Authorization", explicitToken.toUtf8());
    req.setTransferTimeout(30 * 1000);
    QNetworkReply* reply = APPLICATION->network()->get(req);
    QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    QPointer<QObject> guard(ctx);
    QObject::connect(reply, &QNetworkReply::finished, ctx ? ctx : reply, [reply, guard, ctx, cb]() {
        if (ctx && guard.isNull())
            return;
        Response out;
        out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QJsonParseError parseError{};
        auto doc = QJsonDocument::fromJson(reply->readAll(), &parseError);
        if (parseError.error == QJsonParseError::NoError)
            out.json = doc;
        out.ok = reply->error() == QNetworkReply::NoError && out.status == 200 && out.json.isObject();
        if (!out.ok) {
            const QString detail = reply->error() != QNetworkReply::NoError ? reply->errorString()
                                                                            : QStringLiteral("HTTP %1").arg(out.status);
            out.error = QCoreApplication::translate("ModrinthShared", "Token validation failed: %1").arg(detail);
        }
        if (cb)
            cb(out);
    });
}

void lookupUserByName(QObject* ctx, const QString& name, Callback cb)
{
    getJson(ctx, QUrl(apiBase() + "/user/" + QString::fromUtf8(QUrl::toPercentEncoding(name))), Auth::None, std::move(cb));
}

/** Deliver a canned response the same way a real one would arrive: queued,
 *  guarded by the context's lifetime, and only if a callback exists. */
static void deliverEmptyArray(QObject* ctx, const Callback& cb)
{
    if (!cb)
        return;
    Response empty;
    empty.ok = true;
    empty.json = QJsonDocument(QJsonArray());
    QMetaObject::invokeMethod(ctx ? ctx : qApp, [cb, empty]() { cb(empty); }, Qt::QueuedConnection);
}

void getUsersByIds(QObject* ctx, const QStringList& ids, Callback cb)
{
    if (ids.isEmpty()) {
        deliverEmptyArray(ctx, cb);
        return;
    }
    getJson(ctx, QUrl(apiBase() + "/users?ids=" + idsQuery(ids)), Auth::None, std::move(cb));
}

void lookupVersionFiles(QObject* ctx, const QStringList& sha1Hashes, Callback cb)
{
    QJsonObject payload;
    QJsonArray hashes;
    for (const auto& h : sha1Hashes)
        hashes.append(h);
    payload["hashes"] = hashes;
    payload["algorithm"] = "sha1";
    sendJson(ctx, "POST", QUrl(apiBase() + "/version_files"), payload, Auth::None, std::move(cb));
}

void getVersionsBulk(QObject* ctx, const QStringList& versionIds, Callback cb)
{
    if (versionIds.isEmpty()) {
        deliverEmptyArray(ctx, cb);
        return;
    }
    getJson(ctx, QUrl(apiBase() + "/versions?ids=" + idsQuery(versionIds)), Auth::None, std::move(cb));
}

void getProjectsBulk(QObject* ctx, const QStringList& projectIds, Callback cb)
{
    if (projectIds.isEmpty()) {
        deliverEmptyArray(ctx, cb);
        return;
    }
    getJson(ctx, QUrl(apiBase() + "/projects?ids=" + idsQuery(projectIds)), Auth::None, std::move(cb));
}

void getNotifications(QObject* ctx, Callback cb)
{
    getJson(ctx, QUrl(apiBase() + "/user/" + userId() + "/notifications"), Auth::Labrinth, std::move(cb));
}

// ---------------------------------------------------------------------------
// Shared-instances service

void fetchBytes(QObject* ctx, const QUrl& url, Callback cb)
{
    request(ctx, "GET", url, QByteArray(), QByteArray(), Auth::None, std::move(cb));
}

void createRemoteInstance(QObject* ctx, const QString& name, Callback cb)
{
    QJsonObject payload;
    payload["name"] = name;
    sendJson(ctx, "POST", serviceUrl("/instances"), payload, Auth::ServiceBearer, std::move(cb));
}

void getInstanceInfo(QObject* ctx, const QString& id, Callback cb)
{
    getJson(ctx, serviceUrl("/instances/" + id), Auth::ServiceBearer, std::move(cb));
}

void renameRemoteInstance(QObject* ctx, const QString& id, const QString& name, Callback cb)
{
    QJsonObject payload;
    payload["name"] = name;
    sendJson(ctx, "PATCH", serviceUrl("/instances/" + id), payload, Auth::ServiceBearer,
             [cb](const Response& res) {
                 // 405 = service build without rename support; not fatal.
                 if (!res.ok && res.status == 405) {
                     Response tolerated = res;
                     tolerated.ok = true;
                     cb(tolerated);
                     return;
                 }
                 cb(res);
             });
}

void deleteRemoteInstance(QObject* ctx, const QString& id, Callback cb)
{
    request(ctx, "DELETE", serviceUrl("/instances/" + id), QByteArray(), QByteArray(), Auth::ServiceBearer,
            [cb](const Response& res) {
                if (!res.ok && (res.status == 404 || res.status == 410)) {
                    Response tolerated = res;
                    tolerated.ok = true;
                    cb(tolerated);
                    return;
                }
                cb(res);
            });
}

void getMembers(QObject* ctx, const QString& id, Callback cb)
{
    getJson(ctx, serviceUrl("/instances/" + id + "/users"), Auth::ServiceBearer, std::move(cb));
}

void addMembers(QObject* ctx, const QString& id, const QStringList& userIds, Callback cb)
{
    QJsonObject payload;
    QJsonArray arr;
    for (const auto& uid : userIds)
        arr.append(uid);
    payload["user_ids"] = arr;
    sendJson(ctx, "POST", serviceUrl("/instances/" + id + "/users"), payload, Auth::ServiceBearer, std::move(cb));
}

void removeMembers(QObject* ctx, const QString& id, const QStringList& userIds, Callback cb)
{
    QJsonObject payload;
    QJsonArray arr;
    for (const auto& uid : userIds)
        arr.append(uid);
    payload["user_ids"] = arr;
    sendJson(ctx, "DELETE", serviceUrl("/instances/" + id + "/users"), payload, Auth::ServiceBearer, std::move(cb));
}

void getLatestVersion(QObject* ctx, const QString& id, Callback cb)
{
    getJson(ctx, serviceUrl("/instances/" + id + "/versions"), Auth::ServiceBearer, std::move(cb));
}

void getVersion(QObject* ctx, const QString& id, int number, Callback cb)
{
    getJson(ctx, serviceUrl("/instances/" + id + "/versions/" + QString::number(number)), Auth::ServiceBearer, std::move(cb));
}

void createVersion(QObject* ctx, const QString& id, const QJsonObject& payload, Callback cb)
{
    sendJson(ctx, "POST", serviceUrl("/instances/" + id + "/versions"), payload, Auth::ServiceBearer, std::move(cb));
}

void uploadBytes(QObject* ctx, const QUrl& uploadUrl, const QByteArray& bytes, Callback cb)
{
    // Uploads must stay on the shared-instances service origin (same check as
    // the official app makes).
    if (QUrl(serviceBaseUrl()).host().compare(uploadUrl.host(), Qt::CaseInsensitive) != 0) {
        Response bad;
        bad.error = QCoreApplication::translate("ModrinthShared", "Upload URL has an unexpected origin: %1").arg(uploadUrl.host());
        if (cb)
            QMetaObject::invokeMethod(ctx ? ctx : qApp, [cb, bad]() { cb(bad); }, Qt::QueuedConnection);
        return;
    }
    // The service requires the SHA-512 of the body on every file upload (the
    // official app sends it too); without it the PUT is rejected with 400.
    request(ctx, "PUT", uploadUrl, "application/octet-stream", bytes, Auth::ServiceBearer, std::move(cb),
            { { "x-file-sha512", Hashing::hash(bytes, Hashing::Algorithm::Sha512).toUtf8() } });
}

static void sendFile(QObject* ctx, const QUrl& uploadUrl, const QString& filePath, const QString& sha512, Callback cb);

void uploadFile(QObject* ctx, const QUrl& uploadUrl, const QString& filePath, Callback cb)
{
    auto deliverError = [ctx, cb](const QString& error) {
        if (!cb)
            return;
        Response bad;
        bad.error = error;
        QMetaObject::invokeMethod(ctx ? ctx : qApp, [cb, bad]() { cb(bad); }, Qt::QueuedConnection);
    };

    if (QUrl(serviceBaseUrl()).host().compare(uploadUrl.host(), Qt::CaseInsensitive) != 0) {
        deliverError(QCoreApplication::translate("ModrinthShared", "Upload URL has an unexpected origin: %1").arg(uploadUrl.host()));
        return;
    }

    // The service requires the SHA-512 of the body on every file upload (the
    // official app sends it too); without it the PUT is rejected with 400.
    // Hashing streams the file once before the upload streams it again, so
    // memory stays flat even for very large jars and config bundles.
    // Off the GUI thread: a large file takes seconds.
    auto* hashing = new QFutureWatcher<QString>(ctx ? ctx : qApp);
    QObject::connect(hashing, &QFutureWatcher<QString>::finished, hashing, [hashing, ctx, uploadUrl, filePath, cb, deliverError] {
        hashing->deleteLater();
        const QString sha512 = hashing->result();
        if (sha512.isEmpty())
            deliverError(QCoreApplication::translate("ModrinthShared", "Could not hash %1 for upload").arg(filePath));
        else
            sendFile(ctx, uploadUrl, filePath, sha512, cb);
    });
    hashing->setFuture(QtConcurrent::run([filePath] { return Hashing::hash(filePath, Hashing::Algorithm::Sha512); }));
}

static void sendFile(QObject* ctx, const QUrl& uploadUrl, const QString& filePath, const QString& sha512, Callback cb)
{
    auto* file = new QFile(filePath);
    if (!file->open(QIODevice::ReadOnly)) {
        delete file;
        Response bad;
        bad.error = QCoreApplication::translate("ModrinthShared", "Could not open %1 for upload").arg(filePath);
        if (cb)
            cb(bad);
        return;
    }

    QNetworkRequest req(uploadUrl);
    req.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent().toUtf8());
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
    req.setHeader(QNetworkRequest::ContentLengthHeader, file->size());
    req.setRawHeader("Authorization", "Bearer " + token().toUtf8());
    req.setRawHeader("x-file-sha512", sha512.toUtf8());
    req.setTransferTimeout(5 * 60 * 1000);

    // Streaming from the QFile keeps memory flat regardless of file size.
    QNetworkReply* reply = APPLICATION->network()->sendCustomRequest(req, "PUT", file);
    file->setParent(reply);  // the stream is reaped with the reply
    QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    QPointer<QObject> guard(ctx);
    QObject::connect(reply, &QNetworkReply::finished, ctx ? ctx : reply, [reply, guard, ctx, cb, uploadUrl]() {
        if (ctx && guard.isNull())
            return;
        Response out;
        out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->readAll();
        out.body = data;
        out.ok = (reply->error() == QNetworkReply::NoError) && out.status >= 200 && out.status < 300;
        if (!out.ok) {
            const QString detail = data.isEmpty() ? reply->errorString() : QString::fromUtf8(data.left(200));
            out.error = plainError("PUT", uploadUrl, out.status, detail);
        }
        if (cb)
            cb(out);
    });
}

void uploadIcon(QObject* ctx, const QString& id, const QByteArray& bytes, Callback cb)
{
    request(ctx, "PUT", serviceUrl("/instances/" + id + "/icon"), "application/octet-stream", bytes, Auth::ServiceBearer,
            std::move(cb));
}

void createInvite(QObject* ctx, const QString& id, int maxAgeSeconds, int maxUses, Callback cb)
{
    QJsonObject payload;
    payload["max_age"] = maxAgeSeconds;
    payload["max_uses"] = maxUses;
    sendJson(ctx, "POST", serviceUrl("/instances/" + id + "/invites"), payload, Auth::ServiceBearer, std::move(cb));
}

void getInviteInfo(QObject* ctx, const QString& inviteId, Callback cb)
{
    getJson(ctx, serviceUrl("/invites/" + QString::fromUtf8(QUrl::toPercentEncoding(inviteId))), Auth::None, std::move(cb));
}

void acceptInvite(QObject* ctx, const QString& instanceId, const QString& inviteId, Callback cb)
{
    request(ctx, "POST", serviceUrl("/instances/" + instanceId + "/invites/" + inviteId), QByteArray(), QByteArray(),
            Auth::ServiceBearer, [cb](const Response& res) {
                // "already has access" is success for our purposes.
                if (!res.ok && res.status == 400 && res.error.contains("already has access")) {
                    Response tolerated = res;
                    tolerated.ok = true;
                    cb(tolerated);
                    return;
                }
                cb(res);
            });
}

void acceptPendingInvite(QObject* ctx, const QString& instanceId, Callback cb)
{
    request(ctx, "POST", serviceUrl("/instances/" + instanceId + "/invites/pending"), QByteArray(), QByteArray(),
            Auth::ServiceBearer, std::move(cb));
}

void declinePendingInvite(QObject* ctx, const QString& instanceId, Callback cb)
{
    request(ctx, "DELETE", serviceUrl("/instances/" + instanceId + "/invites/pending"), QByteArray(), QByteArray(),
            Auth::ServiceBearer, [cb](const Response& res) {
                if (!res.ok && res.status == 404) {
                    Response tolerated = res;
                    tolerated.ok = true;
                    cb(tolerated);
                    return;
                }
                cb(res);
            });
}

QString inviteLink(const QString& inviteId)
{
    return siteUrl() + "/share/" + QString::fromUtf8(QUrl::toPercentEncoding(inviteId));
}

bool isTrustedDownloadUrl(const QUrl& url)
{
    if (!url.isValid() || url.scheme() != QLatin1String("https"))
        return false;
    const QString host = url.host().toLower();
    if (host == QLatin1String("modrinth.com") || host.endsWith(QLatin1String(".modrinth.com")))
        return true;
    // The service stores owner-uploaded files in Cloudflare R2 and hands out
    // presigned links on its bucket: shared-instances.<account>.r2.cloudflarestorage.com
    // The bucket label is fixed and the account label is a hex id; a link to
    // somebody else's bucket on the same storage host does not pass.
    static const QRegularExpression r2Host(QStringLiteral("^shared-instances\\.[0-9a-f]{16,64}\\.r2\\.cloudflarestorage\\.com$"));
    return r2Host.match(host).hasMatch();
}

QString parseInviteRef(const QString& ref)
{
    // Invite ids are plain base62; anything else never reaches the API.
    static const QRegularExpression idPattern(QStringLiteral("^[0-9A-Za-z]{1,64}$"));

    QString candidate = ref.trimmed();
    // Accept links pasted without a scheme ("modrinth.com/share/abc"); a bare
    // invite id never contains a slash, so this cannot misparse one.
    QUrl url = candidate.contains('/') ? QUrl::fromUserInput(candidate) : QUrl(candidate);
    if (url.isValid() && !url.host().isEmpty()) {
        // Only trust share links that actually point at Modrinth, or at Portal's
        // website, which hands the same invite out as /join/<id>; a link from
        // any other site must not be treated as an invite.
        const QString host = url.host().toLower();
        auto parts = url.path().split('/', Qt::SkipEmptyParts);
        if (host == QLatin1String("portallauncher.com") || host == QLatin1String("www.portallauncher.com")) {
            if (parts.size() != 2 || parts.first() != QLatin1String("join"))
                return {};
            return idPattern.match(parts.at(1)).hasMatch() ? parts.at(1) : QString();
        }
        if (host != QLatin1String("modrinth.com") && !host.endsWith(QLatin1String(".modrinth.com")))
            return {};
        int idx = parts.indexOf("share");
        if (idx == -1 || idx + 1 >= parts.size())
            return {};
        candidate = parts[idx + 1];
    }
    return idPattern.match(candidate).hasMatch() ? candidate : QString();
}

}  // namespace ModrinthShared
