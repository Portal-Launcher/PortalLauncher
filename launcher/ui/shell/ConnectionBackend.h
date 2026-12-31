// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

#include "net/LineCheck.h"

namespace Portal {

class Window;

// The internet connection, for the window: whether there is one, the speed limit that holds, and the check
// that finds out what is wrong with it.
class Connection : public QObject {
    Q_OBJECT
    // Nothing gets through; what is installed still plays.
    Q_PROPERTY(bool offline READ offline NOTIFY changed)
    // There is a network, but the servers asked last did not answer.
    Q_PROPERTY(bool troubled READ troubled NOTIFY changed)
    // The network has a page somebody signs in on first, the way hotels and trains do it.
    Q_PROPERTY(bool signInPage READ signInPage NOTIFY changed)
    // The speed downloads are held to right now, in words; empty when they are not.
    Q_PROPERTY(QString limit READ limit NOTIFY limitChanged)
    // No speed is set by hand and a game is up: downloads go slower by themselves, or were let go for this time.
    Q_PROPERTY(bool makingWay READ makingWay NOTIFY limitChanged)
    Q_PROPERTY(bool fullSpeed READ fullSpeed WRITE setFullSpeed NOTIFY limitChanged)
    // The speeds to choose from: [{ value (KiB a second), label }].
    Q_PROPERTY(QVariantList speeds READ speeds NOTIFY limitChanged)

    // idle, running, done
    Q_PROPERTY(QString state READ state NOTIFY checkChanged)
    // Each service: { name, how: "waiting" | "works" | "slow" | "failed", detail }
    Q_PROPERTY(QVariantList answers READ answers NOTIFY checkChanged)
    // What it comes down to and what helps, once done. `tone` is "good", "warning" or "danger".
    Q_PROPERTY(QString verdict READ verdict NOTIFY checkChanged)
    Q_PROPERTY(QString advice READ advice NOTIFY checkChanged)
    Q_PROPERTY(QString tone READ tone NOTIFY checkChanged)

   public:
    explicit Connection(QObject* parent);
    static Connection* of(Window* window);

    bool offline() const;
    bool troubled() const;
    bool signInPage() const;
    QString limit() const;
    bool makingWay() const;
    bool fullSpeed() const;
    void setFullSpeed(bool full);
    QVariantList speeds() const;
    QString state() const { return m_state; }
    QVariantList answers() const;
    QString verdict() const { return m_verdict; }
    QString advice() const { return m_advice; }
    QString tone() const { return m_tone; }

    Q_INVOKABLE void check();
    Q_INVOKABLE void stop();
    // The result as a few lines of text, for whoever is helping.
    Q_INVOKABLE void copy();

   signals:
    void changed();
    void limitChanged();
    void checkChanged();
    void cameBack();
    void copied();

   private:
    void attend();
    void conclude();
    void say(const char* tone, const QString& verdict, const QString& advice);

    Net::LineCheck m_check;
    QString m_state = QStringLiteral("idle");
    QString m_verdict;
    QString m_advice;
    QString m_tone;
    bool m_attending = false;
};

}  // namespace Portal
