// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher fork - Modrinth Shared Instances support
 *
 *  Client for Modrinth's shared-instances service (the backend behind the
 *  official Modrinth App's "Share instance with friends" feature) plus the
 *  handful of main-API (labrinth) calls the feature needs.
 */
#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QUrl>
#include <functional>

namespace ModrinthShared {

/** Broadcasts session lifecycle so long-lived listeners (friends presence,
 *  panels) can react to sign-in, sign-out and token changes right away
 *  instead of discovering them on the next failed request. */
class SessionNotifier : public QObject {
    Q_OBJECT
   public:
    static SessionNotifier* get();

   signals:
    /** Emitted after storeSession() and clearSession() have updated settings. */
    void sessionChanged();
};

QString serviceBaseUrl();  // https://shared-instances.modrinth.com/v1
QString siteUrl();         // https://modrinth.com

// File name of the fork's share-metadata external file (optional-mods lists).
extern const char* SHARE_META_FILE_NAME;

struct Response {
    bool ok = false;
    int status = 0;
    QString error;
    QJsonDocument json;
    QByteArray body;
};
using Callback = std::function<void(const Response&)>;

enum class Auth {
    None,           // no Authorization header
    Labrinth,       // Authorization: <token>   (api.modrinth.com style)
    ServiceBearer,  // Authorization: Bearer <token> (shared-instances service)
};

// --- Session (stored in global settings, next to the existing ModrinthToken) ---
QString token();
bool isSignedIn();
/** True when the token is a browser-login session (refreshable), false for a
 *  hand-entered personal token. */
bool tokenIsSession();
QString userId();
QString username();
void storeSession(const QString& token, const QString& userId, const QString& username, bool isSession);
void clearSession();
/** Renews a browser sign-in when it is old. `then` runs once the token that is there may be used: at once, or
 *  after the renewal, whether or not it worked. */
void refreshSessionIfNeeded(QObject* ctx, std::function<void()> then = {});
enum class Session {
    Usable,   // renewed: ask again
    Over,     // Modrinth takes neither the token nor a renewal of it
    Unknown,  // nobody could be asked; the sign-in stays as it is
};
/** For whoever got a 401. A renewal ends the token before it, so there is only ever one on its way, which belongs
 *  to nobody in particular, and everybody who asks meanwhile gets its answer. */
void sessionRefused(QObject* ctx, std::function<void(Session)> then);

// --- Generic plumbing ---
void request(QObject* ctx,
             const QByteArray& verb,
             const QUrl& url,
             const QByteArray& contentType,
             const QByteArray& body,
             Auth auth,
             Callback cb,
             const QList<QPair<QByteArray, QByteArray>>& extraHeaders = {});
void sendJson(QObject* ctx, const QByteArray& verb, const QUrl& url, const QJsonObject& payload, Auth auth, Callback cb);
void getJson(QObject* ctx, const QUrl& url, Auth auth, Callback cb);

// --- Main API (labrinth) ---
void validateToken(QObject* ctx, const QString& explicitToken, Callback cb);  // GET /user
void refreshSession(QObject* ctx, Callback cb);                               // POST /session/refresh, one at a time
void lookupUserByName(QObject* ctx, const QString& name, Callback cb);
void getUsersByIds(QObject* ctx, const QStringList& ids, Callback cb);
void lookupVersionFiles(QObject* ctx, const QStringList& sha1Hashes, Callback cb);  // POST /version_files
void getVersionsBulk(QObject* ctx, const QStringList& versionIds, Callback cb);
void getProjectsBulk(QObject* ctx, const QStringList& projectIds, Callback cb);
void getNotifications(QObject* ctx, Callback cb);  // GET /user/{id}/notifications

/** Plain unauthenticated GET of a (pre-signed) URL; bytes arrive in Response::body. */
void fetchBytes(QObject* ctx, const QUrl& url, Callback cb);

// --- Shared-instances service ---
void createRemoteInstance(QObject* ctx, const QString& name, Callback cb);
/** GET /instances/{id} → { name, icon (pre-signed URL), quarantine } */
void getInstanceInfo(QObject* ctx, const QString& id, Callback cb);
void renameRemoteInstance(QObject* ctx, const QString& id, const QString& name, Callback cb);
void deleteRemoteInstance(QObject* ctx, const QString& id, Callback cb);
void getMembers(QObject* ctx, const QString& id, Callback cb);
void addMembers(QObject* ctx, const QString& id, const QStringList& userIds, Callback cb);
void removeMembers(QObject* ctx, const QString& id, const QStringList& userIds, Callback cb);
void getLatestVersion(QObject* ctx, const QString& id, Callback cb);
void getVersion(QObject* ctx, const QString& id, int number, Callback cb);  // GET /instances/{id}/versions/{number}
void createVersion(QObject* ctx, const QString& id, const QJsonObject& payload, Callback cb);
void uploadBytes(QObject* ctx, const QUrl& uploadUrl, const QByteArray& bytes, Callback cb);
/** Streams a file from disk instead of reading it into memory first; use for
 *  anything that can be large (mod jars during a push). */
void uploadFile(QObject* ctx, const QUrl& uploadUrl, const QString& filePath, Callback cb);
void uploadIcon(QObject* ctx, const QString& id, const QByteArray& bytes, Callback cb);
void createInvite(QObject* ctx, const QString& id, int maxAgeSeconds, int maxUses, Callback cb);
void getInviteInfo(QObject* ctx, const QString& inviteId, Callback cb);  // unauthenticated
void acceptInvite(QObject* ctx, const QString& instanceId, const QString& inviteId, Callback cb);
void acceptPendingInvite(QObject* ctx, const QString& instanceId, Callback cb);
void declinePendingInvite(QObject* ctx, const QString& instanceId, Callback cb);

QString inviteLink(const QString& inviteId);
/** Extracts the invite id from a modrinth.com/share/... link or returns the input unchanged. */
QString parseInviteRef(const QString& ref);

/** Whether a file URL handed out by the shared-instances service may be
 *  downloaded into an instance. Modrinth-hosted content comes from
 *  *.modrinth.com; files the pack owner uploaded are served from the
 *  service's own bucket as presigned R2 links. Anything else is refused,
 *  since it could feed unverified jars straight into mods/. */
bool isTrustedDownloadUrl(const QUrl& url);

}  // namespace ModrinthShared
