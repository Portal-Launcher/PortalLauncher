// SPDX-License-Identifier: GPL-3.0-only
#include "GoogleDrive.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimeZone>
#include <QTimer>
#include <QUrlQuery>

#include <algorithm>
#include <limits>
#include <memory>
#include <utility>

Q_LOGGING_CATEGORY(driveLog, "portal.drive")

namespace PortalAccount {

namespace {

const QString kScope = QStringLiteral("https://www.googleapis.com/auth/drive.file");
constexpr int kPatience = 10 * 60 * 1000;
constexpr int kTimeout = 60'000;
constexpr qint64 kLongestAnswer = 16 * 1024 * 1024;
const QString kFileFields = QStringLiteral("id,md5Checksum,size,resourceKey");

QByteArray freshWord()
{
    QByteArray out(32, Qt::Uninitialized);
    QRandomGenerator::system()->generate(reinterpret_cast<quint32*>(out.data()), reinterpret_cast<quint32*>(out.data() + out.size()));
    return out.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

// What stands in the browser when it is done. The player is looking at it, so it says where to go.
QByteArray page(const QString& title, const QString& text)
{
    return QStringLiteral("<!doctype html><html lang=\"en\"><meta charset=\"utf-8\"><title>%1</title>"
                          "<style>html{height:100%}body{margin:0;height:100%;display:grid;place-content:center;text-align:center;background:#0f0d14;color:#f2eff7;"
                          "font:16px/1.5 'Segoe UI',system-ui,sans-serif}h1{font-size:28px;font-weight:600;margin:0 0 8px}p{margin:0;color:#b6aec4}</style>"
                          "<h1>%1</h1><p>%2</p></html>")
        .arg(title.toHtmlEscaped(), text.toHtmlEscaped())
        .toUtf8();
}

}  // namespace

GoogleDrive::GoogleDrive(QNetworkAccessManager* network, Project project, Store store, QObject* parent)
    : QObject(parent), m_network(network), m_project(std::move(project)), m_store(std::move(store))
{
    m_patience.setSingleShot(true);
    m_patience.setInterval(kPatience);
    connect(&m_patience, &QTimer::timeout, this, &GoogleDrive::stopConnecting);
    reload();
}

GoogleDrive::~GoogleDrive() = default;

void GoogleDrive::setState(State state, const QString& problem)
{
    m_state = state;
    m_problem = problem;
    emit changed();
}

void GoogleDrive::reload()
{
    ++m_round;
    m_renewing = false;
    m_token.clear();
    m_patience.stop();
    if (m_server)
        m_server->deleteLater();
    m_server = nullptr;
    const auto waiting = std::exchange(m_waiting, {});
    const QJsonObject kept = offered() ? QJsonDocument::fromJson(m_store.load()).object() : QJsonObject();
    m_refresh = kept.value(QStringLiteral("refresh")).toString().toLatin1();
    m_accountId = kept.value(QStringLiteral("account")).toString();
    m_address = kept.value(QStringLiteral("address")).toString();
    m_since = static_cast<qint64>(kept.value(QStringLiteral("since")).toDouble());
    const bool known = !m_accountId.isEmpty();
    setState(!known ? State::None : m_refresh.isEmpty() ? State::Lost : State::Connected);
    for (const auto& one : waiting)
        one(Answer{ .trouble = Trouble::SignedOut });
}

void GoogleDrive::keep()
{
    if (m_accountId.isEmpty())
        return m_store.save({});
    m_store.save(QJsonDocument(QJsonObject{ { QStringLiteral("refresh"), QString::fromLatin1(m_refresh) },
                                            { QStringLiteral("account"), m_accountId },
                                            { QStringLiteral("address"), m_address },
                                            { QStringLiteral("since"), static_cast<double>(m_since) } })
                     .toJson(QJsonDocument::Compact));
}

// ---------------------------------------------------------------------------
// Connecting

void GoogleDrive::connectNow(const std::function<void(const QUrl&)>& open)
{
    if (!offered())
        return;
    if (m_server)
        m_server->deleteLater();
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, &GoogleDrive::browserCame);
    // Only this PC can reach it, and only until the browser came back.
    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        qCWarning(driveLog) << "listen:" << m_server->errorString();
        m_server->deleteLater();
        m_server = nullptr;
        return setState(m_accountId.isEmpty() ? State::None : m_state, tr("Portal can't wait for the browser on this PC. A firewall may be in the way."));
    }
    m_verifier = freshWord();
    m_say = freshWord();
    const QByteArray challenge = QCryptographicHash::hash(m_verifier, QCryptographicHash::Sha256).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("client_id"), m_project.client);
    query.addQueryItem(QStringLiteral("redirect_uri"), QStringLiteral("http://127.0.0.1:%1").arg(m_server->serverPort()));
    query.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    query.addQueryItem(QStringLiteral("scope"), kScope);
    query.addQueryItem(QStringLiteral("code_challenge"), QString::fromLatin1(challenge));
    query.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
    query.addQueryItem(QStringLiteral("state"), QString::fromLatin1(m_say));
    // Which account is theirs to say, and only a fresh yes brings a permission that lasts.
    query.addQueryItem(QStringLiteral("access_type"), QStringLiteral("offline"));
    query.addQueryItem(QStringLiteral("prompt"), QStringLiteral("select_account%20consent"));
    QUrl url = m_project.signIn;
    url.setQuery(query);
    m_patience.start();
    setState(State::Connecting);
    if (open)
        open(url);
    else
        QDesktopServices::openUrl(url);
}

void GoogleDrive::stopConnecting()
{
    if (m_state != State::Connecting)
        return;
    m_patience.stop();
    if (m_server)
        m_server->deleteLater();
    m_server = nullptr;
    ++m_round;
    setState(m_accountId.isEmpty() ? State::None : m_refresh.isEmpty() ? State::Lost : State::Connected);
}

void GoogleDrive::browserCame()
{
    while (QTcpSocket* socket = m_server ? m_server->nextPendingConnection() : nullptr) {
        // The page still has to reach the browser when the server is gone.
        socket->setParent(this);
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        QTimer::singleShot(10'000, socket, &QTcpSocket::abort);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
            // One line is all that matters: GET /?code=...&state=... HTTP/1.1
            if (!socket->canReadLine()) {
                if (socket->bytesAvailable() > 16 * 1024)
                    socket->abort();
                return;
            }
            const QByteArray line = socket->readLine(16 * 1024).trimmed();
            socket->disconnect(this);
            const auto answer = [socket](const QByteArray& status, const QByteArray& body) {
                socket->write("HTTP/1.1 " + status + "\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            };
            const QList<QByteArray> words = line.split(' ');
            const QUrl url = words.size() == 3 && words.at(0) == "GET" ? QUrl(QString::fromLatin1(words.at(1))) : QUrl();
            const QUrlQuery query(url);
            // Anything on this PC can knock here. Only the one browser window that was opened knows the word.
            if (m_state != State::Connecting || url.path() != QLatin1String("/") || query.queryItemValue(QStringLiteral("state")).toLatin1() != m_say)
                return answer("404 Not Found", {});
            const QString code = query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
            m_say = freshWord();
            if (code.isEmpty()) {
                answer("200 OK", page(tr("Not connected"), tr("Nothing was changed. You can close this page.")));
                stopConnecting();
                return;
            }
            answer("200 OK", page(tr("You can go back to Portal"), tr("You can close this page.")));
            const QString back = QStringLiteral("http://127.0.0.1:%1").arg(m_server->serverPort());
            m_server->close();
            gotCode(code, QString::fromLatin1(m_verifier), back);
        });
    }
}

void GoogleDrive::gotCode(const QString& code, const QString& verifier, const QString& back)
{
    QUrlQuery body;
    const auto add = [&body](const char* name, const QString& value) { body.addQueryItem(QString::fromLatin1(name), QString::fromLatin1(QUrl::toPercentEncoding(value))); };
    add("client_id", m_project.client);
    if (!m_project.secret.isEmpty())
        add("client_secret", m_project.secret);
    add("code", code);
    add("code_verifier", verifier);
    add("grant_type", QStringLiteral("authorization_code"));
    add("redirect_uri", back);
    QNetworkRequest to = request(m_project.token);
    to.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/x-www-form-urlencoded"));
    hear(this, m_network->post(to, body.toString(QUrl::FullyEncoded).toLatin1()), [this, round = m_round](const Answer& answer) {
        if (round != m_round)
            return;
        const QByteArray refresh = answer.json.value(QStringLiteral("refresh_token")).toString().toLatin1();
        const State before = m_accountId.isEmpty() ? State::None : m_refresh.isEmpty() ? State::Lost : State::Connected;
        if (!answer.ok() || refresh.isEmpty()) {
            qCWarning(driveLog) << "connect:" << answer.status << answer.why;
            return setState(before, answer.trouble == Trouble::Away ? tr("Google didn't answer. Try again in a moment.") : tr("Google didn't give Portal access. Try again."));
        }
        // Google has a box for it that can be left empty.
        if (!answer.json.value(QStringLiteral("scope")).toString().split(QLatin1Char(' ')).contains(kScope))
            return setState(before, tr("The box for Google Drive wasn't ticked, so Portal can't save anything there. Connect again and tick it."));
        m_token = answer.json.value(QStringLiteral("access_token")).toString().toLatin1();
        m_tokenUntil = QDateTime::currentDateTimeUtc().addSecs(answer.json.value(QStringLiteral("expires_in")).toInt(3600) - 60);
        whoIsIt(refresh);
    });
}

void GoogleDrive::whoIsIt(const QByteArray& refresh)
{
    const QUrl url = at(QStringLiteral("/drive/v3/about"), { { QStringLiteral("fields"), QStringLiteral("user(emailAddress,permissionId)") } });
    hear(this, m_network->get(request(url, m_token)), [this, refresh, round = m_round](const Answer& answer) {
        if (round != m_round)
            return;
        const QJsonObject user = answer.json.value(QStringLiteral("user")).toObject();
        const QString id = user.value(QStringLiteral("permissionId")).toString();
        if (!answer.ok() || id.isEmpty()) {
            qCWarning(driveLog) << "about:" << answer.status << answer.why;
            m_token.clear();
            return setState(m_accountId.isEmpty() ? State::None : m_refresh.isEmpty() ? State::Lost : State::Connected, tr("Google Drive didn't answer. Try again in a moment."));
        }
        m_patience.stop();
        m_refresh = refresh;
        m_accountId = id;
        m_address = user.value(QStringLiteral("emailAddress")).toString();
        m_since = QDateTime::currentMSecsSinceEpoch();
        keep();
        setState(State::Connected);
    });
}

void GoogleDrive::disconnectHere()
{
    m_store.save({});
    reload();
}

// ---------------------------------------------------------------------------
// Asking

QNetworkRequest GoogleDrive::request(const QUrl& url, const QByteArray& token) const
{
    QNetworkRequest out(url);
    out.setTransferTimeout(kTimeout);
    // 308 is how Google says that an upload goes on.
    out.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    out.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    out.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    out.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    out.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    if (!token.isEmpty())
        out.setRawHeader("Authorization", "Bearer " + token);
    return out;
}

QUrl GoogleDrive::at(const QString& path, const QList<std::pair<QString, QString>>& query) const
{
    QUrl out = m_project.api;
    out.setPath(path);
    QUrlQuery all;
    for (const auto& [name, value] : query)
        all.addQueryItem(name, QString::fromLatin1(QUrl::toPercentEncoding(value)));
    out.setQuery(all);
    return out;
}

GoogleDrive::Answer GoogleDrive::read(QNetworkReply* reply)
{
    Answer out;
    out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    out.retryAfter = std::clamp(reply->rawHeader("Retry-After").toInt(), 0, 3600);
    out.location = QString::fromLatin1(reply->rawHeader("Location"));
    // "Sun, 27 Dec 2026 10:00:00 GMT", in English wherever this PC is.
    if (const QDateTime said = QLocale::c().toDateTime(QString::fromLatin1(reply->rawHeader("Date")), QStringLiteral("ddd, dd MMM yyyy hh:mm:ss 'GMT'")); said.isValid())
        out.at = QDateTime(said.date(), said.time(), QTimeZone::utc()).toMSecsSinceEpoch();
    out.bytes = reply->readAll();
    if (reply->rawHeader("Content-Type").startsWith("application/json") || out.status >= 400)
        out.json = QJsonDocument::fromJson(out.bytes).object();
    if (out.status == 308) {
        // "bytes=0-524287", and nothing at all while there is nothing.
        const QByteArray range = reply->rawHeader("Range");
        out.received = range.isEmpty() ? 0 : range.mid(range.lastIndexOf('-') + 1).toLongLong() + 1;
        return out;
    }
    if (out.status >= 200 && out.status < 300 && reply->error() == QNetworkReply::NoError)
        return out;
    const QJsonValue error = out.json.value(QStringLiteral("error"));
    out.why = error.isString() ? error.toString() : error.toObject().value(QStringLiteral("errors")).toArray().at(0).toObject().value(QStringLiteral("reason")).toString();
    if (out.status == 401 || out.why == QLatin1String("invalid_grant"))
        out.trouble = Trouble::SignedOut;
    else if (out.status == 404 || out.status == 410)
        out.trouble = Trouble::Gone;
    else if (out.why == QLatin1String("storageQuotaExceeded") || out.why == QLatin1String("teamDriveFileLimitExceeded"))
        out.trouble = Trouble::Full;
    else if (out.status == 429 || out.why.contains(QLatin1String("LimitExceeded")) || out.why == QLatin1String("downloadQuotaExceeded"))
        out.trouble = Trouble::Busy;
    else if (out.status >= 400 && out.status < 500 && out.status != 408)
        out.trouble = Trouble::Refused;
    else
        out.trouble = Trouble::Away;
    return out;
}

void GoogleDrive::hear(QObject* ctx, QNetworkReply* reply, const Then& then, qint64 most)
{
    if (most <= 0)
        most = kLongestAnswer;
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply, most](qint64 received, qint64) {
        if (received > most)
            reply->abort();
    });
    // Nobody is waiting for it any more: it isn't fetched for nothing.
    // Later, when nothing of it can be called any more.
    connect(ctx, &QObject::destroyed, reply, &QNetworkReply::abort, Qt::QueuedConnection);
    connect(reply, &QNetworkReply::finished, ctx, [reply, then] { then(read(reply)); });
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

void GoogleDrive::withToken(QObject* ctx, const std::function<void(const Answer&, const QByteArray&)>& then)
{
    if (m_refresh.isEmpty())
        return then(Answer{ .trouble = Trouble::SignedOut }, {});
    if (!m_token.isEmpty() && QDateTime::currentDateTimeUtc() < m_tokenUntil)
        return then({}, m_token);
    m_waiting.append([this, guard = QPointer<QObject>(ctx), then](const Answer& answer) {
        if (guard)
            then(answer, answer.ok() ? m_token : QByteArray());
    });
    renew();
}

void GoogleDrive::renew()
{
    // Everybody who needs one waits for the same.
    if (std::exchange(m_renewing, true))
        return;
    QByteArray body = "client_id=" + QUrl::toPercentEncoding(m_project.client);
    if (!m_project.secret.isEmpty())
        body += "&client_secret=" + QUrl::toPercentEncoding(m_project.secret);
    body += "&grant_type=refresh_token&refresh_token=" + QUrl::toPercentEncoding(QString::fromLatin1(m_refresh));
    QNetworkRequest to = request(m_project.token);
    to.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/x-www-form-urlencoded"));
    hear(this, m_network->post(to, body), [this, round = m_round](Answer answer) {
        if (round != m_round)
            return;
        m_renewing = false;
        m_token = answer.json.value(QStringLiteral("access_token")).toString().toLatin1();
        m_tokenUntil = QDateTime::currentDateTimeUtc().addSecs(answer.json.value(QStringLiteral("expires_in")).toInt(3600) - 60);
        if (answer.ok() && m_token.isEmpty())
            answer.trouble = Trouble::Away;
        const auto waiting = std::exchange(m_waiting, {});
        // Taken back at Google, or not used for half a year. The address stays, so the player sees which one it was.
        if (answer.trouble == Trouble::SignedOut) {
            m_refresh.clear();
            keep();
            setState(State::Lost);
        }
        for (const auto& one : waiting)
            one(answer);
    });
}

void GoogleDrive::ask(QObject* ctx, const Make& make, const Then& then, bool again)
{
    withToken(ctx, [this, ctx, make, then, again](const Answer& answer, const QByteArray& token) {
        if (!answer.ok())
            return then(answer);
        hear(ctx, make(token), [this, ctx, make, then, again, token](const Answer& said) {
            if (said.trouble == Trouble::SignedOut && again) {
                // It ended early. One more, with a new one.
                if (m_token == token)
                    m_token.clear();
                return ask(ctx, make, then, false);
            }
            if (!said.ok())
                qCInfo(driveLog) << "asked:" << said.status << said.why;
            then(said);
        });
    });
}

void GoogleDrive::room(QObject* ctx, const std::function<void(const Answer&, qint64)>& then)
{
    const QUrl url = at(QStringLiteral("/drive/v3/about"), { { QStringLiteral("fields"), QStringLiteral("storageQuota(limit,usage)") } });
    ask(ctx, [this, url](const QByteArray& token) { return m_network->get(request(url, token)); },
        [then](const Answer& answer) {
            const QJsonObject quota = answer.json.value(QStringLiteral("storageQuota")).toObject();
            // Numbers this long come as text. An account without an end has no limit.
            const QString limit = quota.value(QStringLiteral("limit")).toString();
            then(answer, limit.isEmpty() ? -1 : std::max<qint64>(0, limit.toLongLong() - quota.value(QStringLiteral("usage")).toString().toLongLong()));
        });
}

void GoogleDrive::list(QObject* ctx, const QJsonObject& properties, const Then& then)
{
    QStringList parts{ QStringLiteral("trashed = false") };
    for (auto it = properties.begin(); it != properties.end(); ++it)
        parts.append(QStringLiteral("appProperties has { key='%1' and value='%2' }").arg(it.key(), it.value().toString()));
    listPage(ctx, parts.join(QStringLiteral(" and ")), {}, std::make_shared<QJsonArray>(), then);
}

void GoogleDrive::listPage(QObject* ctx, const QString& query, const QString& page, const std::shared_ptr<QJsonArray>& all, const Then& then)
{
    QList<std::pair<QString, QString>> words{ { QStringLiteral("q"), query },
                                              { QStringLiteral("spaces"), QStringLiteral("drive") },
                                              { QStringLiteral("pageSize"), QStringLiteral("1000") },
                                              { QStringLiteral("fields"), QStringLiteral("nextPageToken,files(id,md5Checksum,size,createdTime,appProperties)") } };
    if (!page.isEmpty())
        words.append({ QStringLiteral("pageToken"), page });
    ask(ctx, [this, url = at(QStringLiteral("/drive/v3/files"), words)](const QByteArray& token) { return m_network->get(request(url, token)); },
        [this, ctx, query, all, then](Answer answer) {
            if (!answer.ok())
                return then(answer);
            for (const auto& one : answer.json.value(QStringLiteral("files")).toArray())
                all->append(one);
            const QString next = answer.json.value(QStringLiteral("nextPageToken")).toString();
            if (!next.isEmpty() && all->size() < 100'000)
                return listPage(ctx, query, next, all, then);
            answer.json.insert(QStringLiteral("files"), *all);
            then(answer);
        });
}

void GoogleDrive::makeFolder(QObject* ctx, const QString& name, const QJsonObject& properties, const Then& then)
{
    const QByteArray body = QJsonDocument(QJsonObject{ { QStringLiteral("name"), name },
                                                       { QStringLiteral("mimeType"), QStringLiteral("application/vnd.google-apps.folder") },
                                                       { QStringLiteral("appProperties"), properties } })
                                .toJson(QJsonDocument::Compact);
    ask(ctx,
        [this, body](const QByteArray& token) {
            QNetworkRequest to = request(at(QStringLiteral("/drive/v3/files"), { { QStringLiteral("fields"), QStringLiteral("id") } }), token);
            to.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json; charset=UTF-8"));
            return m_network->post(to, body);
        },
        then);
}

void GoogleDrive::remove(QObject* ctx, const QString& id, const Then& then)
{
    ask(ctx, [this, id](const QByteArray& token) { return m_network->deleteResource(request(at(QStringLiteral("/drive/v3/files/") + id, {}), token)); }, then);
}

void GoogleDrive::shareByLink(QObject* ctx, const QString& id, const Then& then)
{
    const QByteArray body = QByteArrayLiteral("{\"role\":\"reader\",\"type\":\"anyone\",\"allowFileDiscovery\":false}");
    ask(ctx,
        [this, id, body](const QByteArray& token) {
            QNetworkRequest to = request(at(QStringLiteral("/drive/v3/files/%1/permissions").arg(id), { { QStringLiteral("fields"), QStringLiteral("id") } }), token);
            to.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json; charset=UTF-8"));
            return m_network->post(to, body);
        },
        [this, ctx, id, then](const Answer& answer) {
            if (!answer.ok())
                return then(answer);
            // Only now it is known whether reading it takes more than its ID.
            ask(ctx, [this, id](const QByteArray& token) { return m_network->get(request(at(QStringLiteral("/drive/v3/files/") + id, { { QStringLiteral("fields"), kFileFields } }), token)); }, then);
        });
}

void GoogleDrive::look(QObject* ctx, const QString& id, const Then& then)
{
    ask(ctx, [this, id](const QByteArray& token) { return m_network->get(request(at(QStringLiteral("/drive/v3/files/") + id, { { QStringLiteral("fields"), kFileFields } }), token)); }, then);
}

void GoogleDrive::readOwn(QObject* ctx, const QString& id, qint64 from, qint64 length, qint64 most, const Then& then)
{
    withToken(ctx, [this, ctx, id, from, length, most, then](const Answer& answer, const QByteArray& token) {
        if (!answer.ok())
            return then(answer);
        QNetworkRequest what = request(at(QStringLiteral("/drive/v3/files/") + id, { { QStringLiteral("alt"), QStringLiteral("media") } }), token);
        if (length > 0)
            what.setRawHeader("Range", "bytes=" + QByteArray::number(from) + '-' + QByteArray::number(from + length - 1));
        hear(ctx, m_network->get(what), then, most);
    });
}

void GoogleDrive::readByLink(QObject* ctx, const QString& id, const QString& resource, qint64 from, qint64 length, qint64 most, const Then& then)
{
    QNetworkRequest what = request(at(QStringLiteral("/drive/v3/files/") + id, { { QStringLiteral("alt"), QStringLiteral("media") }, { QStringLiteral("key"), m_project.key } }));
    if (!resource.isEmpty())
        what.setRawHeader("X-Goog-Drive-Resource-Keys", (id + QLatin1Char('/') + resource).toLatin1());
    if (length > 0)
        what.setRawHeader("Range", "bytes=" + QByteArray::number(from) + '-' + QByteArray::number(from + length - 1));
    // Google may hand it out from somewhere else.
    what.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    hear(ctx, m_network->get(what), then, most);
}

void GoogleDrive::begin(QObject* ctx, const QString& name, const QString& folder, const QJsonObject& properties, qint64 size, const Then& then)
{
    const QByteArray body = QJsonDocument(QJsonObject{ { QStringLiteral("name"), name },
                                                       { QStringLiteral("parents"), QJsonArray{ folder } },
                                                       { QStringLiteral("mimeType"), QStringLiteral("application/octet-stream") },
                                                       { QStringLiteral("appProperties"), properties } })
                                .toJson(QJsonDocument::Compact);
    ask(ctx,
        [this, body, size](const QByteArray& token) {
            QNetworkRequest to = request(at(QStringLiteral("/upload/drive/v3/files"), { { QStringLiteral("uploadType"), QStringLiteral("resumable") }, { QStringLiteral("fields"), kFileFields } }), token);
            to.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json; charset=UTF-8"));
            to.setRawHeader("X-Upload-Content-Type", "application/octet-stream");
            to.setRawHeader("X-Upload-Content-Length", QByteArray::number(size));
            return m_network->post(to, body);
        },
        [this, then](Answer answer) {
            if (answer.ok() && !googles(answer.location))
                answer.trouble = Trouble::Away;
            then(answer);
        });
}

// It gets this player's token with every part, so it has to be Google's own, also when it comes from a note on the drive.
bool GoogleDrive::googles(const QString& location) const
{
    const QUrl where(location);
    return where.isValid() && where.scheme() == m_project.api.scheme() && where.authority() == m_project.api.authority();
}

// As if Google didn't know the upload any more: it begins again.
void GoogleDrive::notThere(QObject* ctx, const Then& then)
{
    qCWarning(driveLog) << "an upload is said to go on somewhere else";
    QTimer::singleShot(0, ctx, [then] { then(Answer{ .trouble = Trouble::Gone }); });
}

void GoogleDrive::part(QObject* ctx, const QString& location, const QByteArray& bytes, qint64 from, qint64 size, const Then& then)
{
    if (!googles(location))
        return notThere(ctx, then);
    ask(ctx,
        [this, location, bytes, from, size](const QByteArray& token) {
            QNetworkRequest to = request(QUrl(location), token);
            to.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/octet-stream"));
            to.setRawHeader("Content-Range", "bytes " + QByteArray::number(from) + '-' + QByteArray::number(from + bytes.size() - 1) + '/' + QByteArray::number(size));
            return m_network->put(to, bytes);
        },
        then);
}

void GoogleDrive::reached(QObject* ctx, const QString& location, qint64 size, const Then& then)
{
    if (!googles(location))
        return notThere(ctx, then);
    ask(ctx,
        [this, location, size](const QByteArray& token) {
            QNetworkRequest to = request(QUrl(location), token);
            to.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/octet-stream"));
            to.setRawHeader("Content-Range", "bytes */" + QByteArray::number(size));
            return m_network->put(to, QByteArray());
        },
        then);
}

}  // namespace PortalAccount
