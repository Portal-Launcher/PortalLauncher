// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>

#include <functional>

namespace PortalAccount {

class Service;
struct Reply;

// Something kept with the account as named fields, each with the time it was last changed.
// Field by field is what lets two PCs change different things and both keep theirs.
struct Kept {
    QJsonObject values;
    QJsonObject at;  // field → milliseconds since 1970 of its last change; 0 for "as it was found"

    static Kept read(const QJsonObject& body);
    QJsonObject json() const;
    bool operator==(const Kept&) const = default;
};

struct Merged {
    Kept result;
    // The fields whose value here has to change to what the account has.
    QStringList takeHere;
    // Something here is newer than, or missing from, what the account has.
    bool sendThere = false;
};

// The later change of each field wins. At the same time the account's value stays: it is the
// one every other PC already has.
Merged mergeKept(const Kept& here, const Kept& there);

// Keeps chosen things the same on every PC the account is used on: reads the account's copy
// when the account signs in, applies what is newer there, and sends what is newer here a few
// seconds after it changed. Nothing is sent while it is off.
class AccountSync : public QObject {
    Q_OBJECT
   public:
    struct Source {
        QString key;  // one of the keys the service takes: "settings", "look", "favorites", ...
        // Everything this PC has, field by field.
        std::function<QJsonObject()> read;
        // Take these values over. Only fields that changed are given.
        std::function<void(const QJsonObject& changed)> apply;
    };

    explicit AccountSync(Service* service, QObject* parent = nullptr);

    void add(const Source& source);
    // What a source reads may be different now.
    void touched(const QString& key);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);

   signals:
    // Values from another PC were taken over here.
    void applied(const QString& key, int fields);

   private:
    struct State {
        Source source;
        int rev = 0;
        Kept here;
        bool known = false;    // the account's copy has been read since signing in
        bool busy = false;
        bool again = false;
        int tries = 0;
    };

    void start();
    void load(State& state);
    void save(const State& state);
    // Notes what changed here since the last look. True when something did.
    bool look(State& state);
    void pull(const QString& key);
    void push(const QString& key);
    void take(State& state, int rev, const Kept& there);

    Service* m_service;
    QHash<QString, State> m_states;
    QTimer m_soon;
    QStringList m_waiting;
    QString m_account;
    bool m_enabled = true;
};

}  // namespace PortalAccount
