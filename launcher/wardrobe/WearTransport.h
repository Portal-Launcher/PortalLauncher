// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include "WearPlan.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "net/NetJob.h"

// How a wear request reaches the account. The live one talks to Minecraft's
// services; the recording one only notes what would have been sent and pretends
// to be done, so the whole path up to the request can be run and looked at
// without changing anybody's skin. Scripted runs never get the live one.
namespace Wardrobe {

struct WearRequest {
    QString skinPath;  // the file to upload, when uploadSkin
    WearPlan plan;
    QByteArray picture;  // what is in that file
};

// What a request came to. The skin and the cape are two requests, so one can go through without the other.
struct WearOutcome {
    bool skinOn = false;     // the skin that was sent is on the account
    bool capeOn = false;     // so is the cape, or its absence
    bool confirmed = false;  // the account was asked again after the last request, and answered
    bool unsure = false;     // a request got no answer, and the account could not be asked either
    QString address;         // where Minecraft keeps the skin that was sent; empty when that is not known yet
};

// Puts what is known to be on the account into its profile, also when the account could not be asked again: what
// is worn, and what the next request has to send, are both read from there. Returns WearOutcome::address.
QString settle(MinecraftProfile& profile, const WearRequest& request, const WearOutcome& outcome, const QString& addressBefore);

class WearTransport : public QObject {
    Q_OBJECT

   public:
    using QObject::QObject;

    // Sends the request. Progress comes as stage(), the end as finished(), exactly once.
    virtual void start(const WearRequest& request) = 0;
    // Complete once finished() is on its way.
    const WearOutcome& outcome() const { return m_outcome; }

   signals:
    // What is happening now, in words, and how far along the whole request is (0 to 1).
    void stage(const QString& text, double progress);
    // `reason` is plain words for the person when it did not go through.
    void finished(bool ok, const QString& reason);

   protected:
    WearOutcome m_outcome;
};

class LiveWear : public WearTransport {
    Q_OBJECT

   public:
    explicit LiveWear(MinecraftAccountPtr account, QObject* parent = nullptr);

    void start(const WearRequest& request) override;

    // What a failed request means for the person. `capeOnly` when no skin was sent.
    static QString explain(int httpStatus, const QString& fallback, bool capeOnly = false);

   private:
    void send();
    // The requests are over, one way or another; `reason` says why if not all went through.
    void answered(const QString& reason);
    void confirm(const QString& reason);
    void settled(const QString& reason);
    void finish(bool ok, const QString& reason);

    MinecraftAccountPtr m_account;
    WearRequest m_request;
    NetJob::Ptr m_job;
    Net::Request::Ptr m_skinRequest;
    Net::Request::Ptr m_capeRequest;
    QString m_addressBefore;
    bool m_done = false;
};

class RecordingWear : public WearTransport {
    Q_OBJECT

   public:
    explicit RecordingWear(QObject* parent = nullptr);

    void start(const WearRequest& request) override;

    // The next request ends in this failure instead of going through.
    void failNext(const QString& reason = QString());
    void setStepInterval(int milliseconds) { m_timer.setInterval(milliseconds); }
    // Every request that was handed over, oldest first.
    const QList<WearRequest>& sent() const { return m_sent; }

   private:
    void step();

    QTimer m_timer;
    QList<WearRequest> m_sent;
    QStringList m_stages;
    int m_tick = 0;
    bool m_failing = false;
    QString m_failure;
    bool m_failNext = false;
    QString m_failNextReason;
    static constexpr int Ticks = 12;
};

}  // namespace Wardrobe
