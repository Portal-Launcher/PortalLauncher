// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

#include <functional>

namespace PortalAccount {

class AccountStore;

struct Reply {
    bool ok = false;
    int status = 0;   // 0 when Portal could not be reached
    QString error;    // a code such as "too_many"
    QString message;  // a sentence to show
    QJsonObject body;
    int retryAfter = 0;  // seconds to wait, when the service said "slower"
};

// What the parts that follow the account need of it: who is signed in, what the service last said about them,
// the notes kept on this PC, and a way to call the service. Service is the real one. A test brings its own,
// so that keeping settings and play statistics can be walked through their bad days without a network.
class Account : public QObject {
    Q_OBJECT

   public:
    using Callback = std::function<void(const Reply&)>;

    explicit Account(QObject* parent = nullptr);
    ~Account() override;

    virtual bool signedIn() const = 0;
    // The Minecraft account this is about, also while it is not signed in. Empty: none, or accounts are off.
    virtual QString id() const = 0;
    // What GET /me says. Empty until it has answered.
    virtual const QJsonObject& me() const = 0;
    virtual bool settled() const = 0;
    virtual bool revsKnown() const = 0;
    virtual const QJsonObject& revs() const = 0;
    virtual AccountStore& box() = 0;
    // A call to the service. `path` starts with a slash. The answer never comes once `ctx` is gone.
    virtual void call(QObject* ctx, const QByteArray& verb, const QString& path, const QJsonObject& body, const Callback& then) = 0;

   signals:
    void stateChanged();
    void meChanged();
    void settledChanged();
};

}  // namespace PortalAccount
