// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QCryptographicHash>
#include <QDateTime>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <map>
#include <memory>

#include "portalaccount/GoogleDrive.h"

// As much of Google Drive as Portal uses, on this PC: accounts with files, uploads in parts, reading by link, and
// everything that can go wrong with it.
class FakeGoogle : public QObject {
   public:
    struct File {
        QString id, owner, name;
        QJsonObject properties;
        QByteArray bytes;
        bool folder = false;
        bool shared = false;
        int order = 0;
        qint64 made = 0;
    };
    struct Session {
        QString owner, name;
        QJsonObject properties;
        QByteArray bytes;
        qint64 size = 0;
    };
    std::map<QString, File> files;
    std::map<QString, Session> sessions;
    std::map<QString, QString> finished;  // which file came of a session; Google goes on saying it
    // What was asked, "PUT /upload", and how much went up.
    QStringList asked;
    qint64 uploaded = 0;
    // ---- what goes wrong
    bool down = false;
    bool noLinks = false;
    bool linksDown = false;  // for now
    bool revoked = false;
    qint64 room = -1;      // -1: no end
    qint64 now = 0;        // the time at Google, in ms. 0: the real one
    bool timeless = false; // it doesn't say what time it is
    bool noBytes = false;  // it answers, only what is in the files doesn't come
    bool closed = false;   // it doesn't hand them out, to nobody
    int partsLeft = -1;    // after so many parts nothing answers any more

    FakeGoogle()
    {
        m_server.listen(QHostAddress::LocalHost);
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* socket = m_server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                const auto buffer = std::make_shared<QByteArray>();
                connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer] {
                    *buffer += socket->readAll();
                    while (take(socket, *buffer)) {}
                });
            }
        });
    }

    PortalAccount::GoogleDrive::Project project() const
    {
        const QString base = QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort());
        PortalAccount::GoogleDrive::Project out;
        out.client = "portal";
        out.secret = "not a secret";
        out.key = "link-key";
        out.signIn = QUrl(base + "/signin");
        out.token = QUrl(base + "/token");
        out.api = QUrl(base);
        return out;
    }
    // As if `account` had been connected before.
    static QByteArray connectedAs(const QString& account)
    {
        return QJsonDocument(QJsonObject{ { "refresh", "r-" + account }, { "account", account }, { "address", account + "@example.com" }, { "since", 1 } }).toJson();
    }
    QList<File> of(const QString& owner, const QString& kind) const
    {
        QList<File> out;
        for (const auto& [id, one] : files) {
            if (one.owner == owner && one.properties["portal"].toString() == kind)
                out.append(one);
        }
        return out;
    }

   private:
    struct Asked {
        QByteArray method;
        QUrl url;
        QHash<QByteArray, QByteArray> head;
        QByteArray body;
    };
    static QJsonObject error(const char* reason) { return { { "error", QJsonObject{ { "errors", QJsonArray{ QJsonObject{ { "reason", reason } } } } } } }; }
    void say(QTcpSocket* to, int status, const QByteArray& body, const QByteArray& more = {}, const QByteArray& type = "application/json; charset=UTF-8")
    {
        const QDateTime at = now > 0 ? QDateTime::fromMSecsSinceEpoch(now).toUTC() : QDateTime::currentDateTimeUtc();
        const QByteArray date = timeless ? QByteArray() : QLocale::c().toString(at, QStringLiteral("ddd, dd MMM yyyy hh:mm:ss 'GMT'")).toLatin1();
        to->write("HTTP/1.1 " + QByteArray::number(status) + " x\r\nContent-Type: " + type + "\r\n" + more + (date.isEmpty() ? QByteArray() : "Date: " + date + "\r\n") + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    }
    void say(QTcpSocket* to, int status, const QJsonObject& body, const QByteArray& more = {}) { say(to, status, QJsonDocument(body).toJson(), more); }

    bool take(QTcpSocket* socket, QByteArray& buffer)
    {
        const qsizetype end = buffer.indexOf("\r\n\r\n");
        if (end < 0)
            return false;
        Asked in;
        const QList<QByteArray> lines = buffer.first(end).split('\n');
        const QList<QByteArray> first = lines.at(0).trimmed().split(' ');
        in.method = first.at(0);
        in.url = QUrl::fromEncoded(first.at(1));
        for (qsizetype i = 1; i < lines.size(); i++) {
            const qsizetype colon = lines.at(i).indexOf(':');
            in.head.insert(lines.at(i).first(colon).trimmed().toLower(), lines.at(i).sliced(colon + 1).trimmed());
        }
        const qsizetype length = in.head.value("content-length").toLongLong();
        if (buffer.size() < end + 4 + length)
            return false;
        in.body = buffer.mid(end + 4, length);
        buffer.remove(0, end + 4 + length);
        answer(socket, in);
        return true;
    }

    static QJsonObject shown(const File& one)
    {
        return { { "id", one.id }, { "size", QString::number(one.bytes.size()) }, { "createdTime", one.made > 0 ? QDateTime::fromMSecsSinceEpoch(one.made).toUTC().toString(Qt::ISODateWithMs) : QStringLiteral("2026-01-01T00:00:%1Z").arg(one.order, 6, 10, QLatin1Char('0')) }, { "appProperties", one.properties },
                 { "md5Checksum", QString::fromLatin1(QCryptographicHash::hash(one.bytes, QCryptographicHash::Md5).toHex()) } };
    }
    QString nextId() { return QStringLiteral("file_%1-abcdefgh").arg(++m_count); }

    void answer(QTcpSocket* to, const Asked& in)
    {
        const QString path = in.url.path();
        const QUrlQuery query(in.url);
        asked.append(QString::fromLatin1(in.method) + ' ' + path);
        if (down)
            return say(to, 503, QJsonObject());
        if (path == "/token") {
            const QUrlQuery form(QString::fromLatin1(in.body));
            const QString kind = form.queryItemValue("grant_type");
            const QString who = kind == "refresh_token" ? form.queryItemValue("refresh_token").mid(2) : form.queryItemValue("code");
            if (revoked || who.isEmpty() || (kind != "refresh_token" && form.queryItemValue("code_verifier").size() < 43))
                return say(to, 400, QJsonObject{ { "error", "invalid_grant" } });
            return say(to, 200, QJsonObject{ { "access_token", "t-" + who }, { "refresh_token", "r-" + who }, { "expires_in", 3600 }, { "scope", "https://www.googleapis.com/auth/drive.file" } });
        }
        const QByteArray token = in.head.value("authorization");
        const QString me = token.startsWith("Bearer t-") ? QString::fromLatin1(token.sliced(9)) : QString();
        const QString id = path.startsWith("/drive/v3/files/") ? path.section('/', 4, 4) : QString();
        // By link: only what is shared, and only with the key.
        if (me.isEmpty()) {
            const auto file = files.find(id);
            if (in.method != "GET" || query.queryItemValue("key") != "link-key")
                return say(to, 401, error("required"));
            if (file == files.end() || !file->second.shared)
                return say(to, 404, error("notFound"));
            return give(to, in, file->second);
        }
        if (revoked)
            return say(to, 401, error("authError"));
        if (path == "/drive/v3/about") {
            QJsonObject quota{ { "usage", "0" } };
            if (room >= 0)
                quota.insert("limit", QString::number(room));
            return say(to, 200, QJsonObject{ { "user", QJsonObject{ { "emailAddress", me + "@example.com" }, { "permissionId", me } } }, { "storageQuota", quota } });
        }
        if (path == "/drive/v3/files" && in.method == "GET") {
            QJsonArray out;
            static const QRegularExpression has("key='([^']*)' and value='([^']*)'");
            const QString wanted = query.queryItemValue("q", QUrl::FullyDecoded);
            for (const auto& [name, one] : files) {
                bool fits = one.owner == me;
                for (auto it = has.globalMatch(wanted); it.hasNext();) {
                    const auto match = it.next();
                    fits = fits && one.properties[match.captured(1)].toString() == match.captured(2);
                }
                if (fits)
                    out.append(shown(one));
            }
            return say(to, 200, QJsonObject{ { "files", out } });
        }
        if (path == "/drive/v3/files" && in.method == "POST") {
            const QJsonObject body = QJsonDocument::fromJson(in.body).object();
            File made{ nextId(), me, body["name"].toString(), body["appProperties"].toObject(), {}, true, false, m_count, now };
            files[made.id] = made;
            return say(to, 200, QJsonObject{ { "id", made.id } });
        }
        if (path == "/upload/drive/v3/files") {
            const QJsonObject body = QJsonDocument::fromJson(in.body).object();
            const QString name = QString::number(++m_count);
            sessions[name] = { me, body["name"].toString(), body["appProperties"].toObject(), {}, in.head.value("x-upload-content-length").toLongLong() };
            return say(to, 200, QJsonObject(), "Location: http://127.0.0.1:" + QByteArray::number(m_server.serverPort()) + "/session/" + name.toLatin1() + "\r\n");
        }
        if (path.startsWith("/session/"))
            return part(to, in, path.section('/', 2));
        const auto file = files.find(id);
        if (file == files.end() || file->second.owner != me)
            return say(to, 404, error("notFound"));
        if (in.method == "DELETE") {
            files.erase(file);
            return say(to, 204, QByteArray());
        }
        if (in.method == "POST" && path.endsWith("/permissions")) {
            // What an account of a school says.
            if (linksDown)
                return say(to, 503, QJsonObject());
            if (noLinks)
                return say(to, 403, error("publishOutNotPermitted"));
            file->second.shared = true;
            return say(to, 200, QJsonObject{ { "id", "anyoneWithLink" } });
        }
        if (query.queryItemValue("alt") == "media")
            return give(to, in, file->second);
        say(to, 200, shown(file->second));
    }

    void give(QTcpSocket* to, const Asked& in, const File& file)
    {
        if (noBytes)
            return say(to, 503, QJsonObject());
        if (closed)
            return say(to, 403, error("cannotDownloadFile"));
        static const QRegularExpression range("bytes=(\\d+)-(\\d+)");
        const auto match = range.match(QString::fromLatin1(in.head.value("range")));
        if (!match.hasMatch())
            return say(to, 200, file.bytes, {}, "application/octet-stream");
        const qint64 from = match.captured(1).toLongLong();
        say(to, 206, file.bytes.mid(from, match.captured(2).toLongLong() - from + 1), {}, "application/octet-stream");
    }

    void part(QTcpSocket* to, const Asked& in, const QString& name)
    {
        const auto at = sessions.find(name);
        if (const auto done = finished.find(name); done != finished.end() && files.contains(done->second))
            return say(to, 200, shown(files[done->second]));
        if (at == sessions.end())
            return say(to, 404, QJsonObject());
        Session& session = at->second;
        static const QRegularExpression range("bytes (\\d+)-(\\d+)/(\\d+)");
        const auto match = range.match(QString::fromLatin1(in.head.value("content-range")));
        if (match.hasMatch()) {
            if (partsLeft == 0)
                return to->abort();
            if (partsLeft > 0)
                partsLeft--;
            if (match.captured(1).toLongLong() != session.bytes.size() || (session.bytes.size() + in.body.size() < session.size && in.body.size() % (256 * 1024) != 0))
                return say(to, 400, QJsonObject());
            session.bytes += in.body;
            uploaded += in.body.size();
        }
        if (session.bytes.size() < session.size)
            return say(to, 308, QByteArray(), session.bytes.isEmpty() ? QByteArray() : "Range: bytes=0-" + QByteArray::number(session.bytes.size() - 1) + "\r\n");
        File made{ nextId(), session.owner, session.name, session.properties, session.bytes, false, false, m_count, now };
        files[made.id] = made;
        finished[name] = made.id;
        sessions.erase(at);
        say(to, 200, shown(made));
    }

    QTcpServer m_server;
    int m_count = 0;
};
