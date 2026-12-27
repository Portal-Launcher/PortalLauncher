// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QNetworkRequest>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>

#include <functional>
#include <memory>
#include <utility>

class QNetworkAccessManager;
class QNetworkReply;
class QTcpServer;

namespace PortalAccount {

// This player's own Google Drive, as far as Portal may see it: only the files Portal put there (the permission is
// called drive.file). Signing in happens in the system browser, with Google; Portal never sees a password. What is
// kept is the permission alone, sealed like every other sign-in on this PC, and the address so the player can see
// which account it is. Nothing of it goes to Portal's service.
class GoogleDrive : public QObject {
    Q_OBJECT

   public:
    // The project at Google that Portal is to it. None of this is a secret: Google says so for programs on a PC.
    struct Project {
        QString client;
        QString secret;
        QString key;  // for reading a file by its link
        // Another place, for the tests.
        QUrl signIn = QUrl(QStringLiteral("https://accounts.google.com/o/oauth2/v2/auth"));
        QUrl token = QUrl(QStringLiteral("https://oauth2.googleapis.com/token"));
        QUrl api = QUrl(QStringLiteral("https://www.googleapis.com"));
        bool usable() const { return !client.isEmpty() && !key.isEmpty(); }
    };
    // Where the permission is kept, for the player who is signed in to Portal.
    struct Store {
        std::function<QByteArray()> load;
        std::function<void(const QByteArray&)> save;
    };

    GoogleDrive(QNetworkAccessManager* network, Project project, Store store, QObject* parent = nullptr);
    ~GoogleDrive() override;

    // This build has a project at Google at all.
    bool offered() const { return m_project.usable(); }
    enum class State {
        None,        // never connected
        Connecting,  // the browser is open
        Connected,
        Lost,        // it was, and Google says it isn't any more
    };
    State state() const { return m_state; }
    bool connected() const { return m_state == State::Connected; }
    // Which account it is to Google. A program can't be told another one by its address, which can change.
    QString accountId() const { return m_accountId; }
    QString address() const { return m_address; }
    qint64 since() const { return m_since; }
    // Why connecting did not work, until it is tried again.
    QString problem() const { return m_problem; }

    // Another player is signed in to Portal, or nobody.
    void reload();
    // Opens the browser. `open` is for the tests.
    void connectNow(const std::function<void(const QUrl&)>& open = {});
    void stopConnecting();
    // Only on this PC. Another one of theirs stays connected, and the permission can be taken back at Google.
    void disconnectHere();

    enum class Trouble {
        None,
        Away,       // no answer, or theirs is broken: later
        Busy,       // too much at once: later
        SignedOut,  // has to be connected again
        Full,
        Gone,       // there is no such file (any more), or it was never ours to see
        Refused,    // this account may not do that
    };
    struct Answer {
        Trouble trouble = Trouble::None;
        QString why;        // Google's own word for it, for the log
        int retryAfter = 0;
        int status = 0;
        QJsonObject json;
        QByteArray bytes;
        QString location;       // where an upload goes on
        qint64 received = -1;   // how much of an upload is there
        qint64 at = 0;          // what time it was at Google, in ms. 0 when it wasn't said
        bool ok() const { return trouble == Trouble::None; }
    };
    using Then = std::function<void(const Answer&)>;

    // All of these answer once, and not at all once `ctx` is gone.
    // Room: `free` in bytes, -1 when Google doesn't say or has no end.
    void room(QObject* ctx, const std::function<void(const Answer&, qint64 free)>& then);
    // What Portal has there that carries all of these properties: every page of it.
    void list(QObject* ctx, const QJsonObject& properties, const Then& then);
    void makeFolder(QObject* ctx, const QString& name, const QJsonObject& properties, const Then& then);
    void remove(QObject* ctx, const QString& id, const Then& then);
    // Anybody who knows its ID may read it from now on. The answer has what else they need: "resourceKey".
    void shareByLink(QObject* ctx, const QString& id, const Then& then);
    // Whether one of ours is still there. One in Google's own bin is.
    void look(QObject* ctx, const QString& id, const Then& then);
    // One of ours, with this player's sign-in. `from` and `length` for a part of it, 0 and 0 for all.
    void readOwn(QObject* ctx, const QString& id, qint64 from, qint64 length, qint64 most, const Then& then);
    // Like a friend does, without this player's account. `from` and `length` for a part of it.
    void readByLink(QObject* ctx, const QString& id, const QString& resource, qint64 from, qint64 length, qint64 most, const Then& then);

    // An upload in parts: begin() answers with a `location`, which stays good for a week. part() answers with the file in
    // `json` once all of it is there, before that with `received`. reached() asks how far it got.
    void begin(QObject* ctx, const QString& name, const QString& folder, const QJsonObject& properties, qint64 size, const Then& then);
    void part(QObject* ctx, const QString& location, const QByteArray& bytes, qint64 from, qint64 size, const Then& then);
    void reached(QObject* ctx, const QString& location, qint64 size, const Then& then);
    // Every part but the last is a multiple of this.
    static constexpr qint64 kPart = 256 * 1024;

   signals:
    void changed();

   private:
    bool googles(const QString& location) const;
    void notThere(QObject* ctx, const Then& then);
    void setState(State state, const QString& problem = {});
    void keep();
    void browserCame();
    void gotCode(const QString& code, const QString& verifier, const QString& back);
    void whoIsIt(const QByteArray& refresh);
    // With a token that is still good, or with why there is none.
    void withToken(QObject* ctx, const std::function<void(const Answer&, const QByteArray&)>& then);
    void renew();
    using Make = std::function<QNetworkReply*(const QByteArray& token)>;
    void ask(QObject* ctx, const Make& make, const Then& then, bool again = true);
    void hear(QObject* ctx, QNetworkReply* reply, const Then& then, qint64 most = 0);
    static Answer read(QNetworkReply* reply);
    QNetworkRequest request(const QUrl& url, const QByteArray& token = {}) const;
    QUrl at(const QString& path, const QList<std::pair<QString, QString>>& query) const;
    void listPage(QObject* ctx, const QString& query, const QString& page, const std::shared_ptr<QJsonArray>& all, const Then& then);

    QNetworkAccessManager* m_network;
    Project m_project;
    Store m_store;
    State m_state = State::None;
    QString m_problem;
    QByteArray m_refresh;
    QString m_accountId;
    QString m_address;
    qint64 m_since = 0;
    // Good for an hour, never written down.
    QByteArray m_token;
    QDateTime m_tokenUntil;
    // Goes up whenever the account may be another, so an answer from before is known as that.
    int m_round = 0;
    bool m_renewing = false;
    QList<std::function<void(const Answer&)>> m_waiting;

    QTcpServer* m_server = nullptr;
    QByteArray m_verifier;
    QByteArray m_say;  // what the browser has to bring back
    QTimer m_patience;
};

}  // namespace PortalAccount
