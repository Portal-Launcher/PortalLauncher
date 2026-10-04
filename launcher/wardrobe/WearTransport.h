// SPDX-License-Identifier: GPL-3.0-only
#pragma once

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
};

class WearTransport : public QObject {
    Q_OBJECT

   public:
    using QObject::QObject;

    // Sends the request. Progress comes as stage(), the end as finished(), exactly once.
    virtual void start(const WearRequest& request) = 0;

   signals:
    // What is happening now, in words, and how far along the whole request is (0 to 1).
    void stage(const QString& text, double progress);
    // `reason` is plain words for the person when it did not go through.
    void finished(bool ok, const QString& reason);
};

class LiveWear : public WearTransport {
    Q_OBJECT

   public:
    explicit LiveWear(MinecraftAccountPtr account, QObject* parent = nullptr);

    void start(const WearRequest& request) override;

    // What a failed request means for the person.
    static QString explain(int httpStatus, const QString& fallback);

   private:
    void send();
    void finish(bool ok, const QString& reason);

    MinecraftAccountPtr m_account;
    WearRequest m_request;
    NetJob::Ptr m_job;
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
