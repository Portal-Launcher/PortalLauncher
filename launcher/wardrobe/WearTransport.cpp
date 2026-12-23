// SPDX-License-Identifier: GPL-3.0-only
#include "WearTransport.h"

#include <QDebug>

#include "Application.h"
#include "minecraft/skins/SkinRequests.h"
#include "ui/shell/skin/SkinImage.h"

namespace Wardrobe {

QString settle(MinecraftProfile& profile, const WearRequest& request, const WearOutcome& outcome, const QString& addressBefore)
{
    if (outcome.capeOn)
        profile.currentCape = request.plan.capeId;
    if (!outcome.skinOn)
        return {};
    auto& skin = profile.skin;
    // The service can still answer with the skin from before. The address is the new one when it is another than
    // before, or when the picture there is the one that was sent.
    if (outcome.confirmed && !skin.url.isEmpty() &&
        (skin.url != addressBefore || sameLook(SkinKit::decode(skin.data), SkinKit::decode(request.picture)))) {
        if (skin.data.isEmpty())
            skin.data = request.picture;
        return skin.url;
    }
    // Known by its picture until the account says where it is.
    skin.id.clear();
    skin.url.clear();
    skin.data = request.picture;
    skin.variant = request.plan.variant;
    return {};
}

LiveWear::LiveWear(MinecraftAccountPtr account, QObject* parent) : WearTransport(parent), m_account(std::move(account)) {}

QString LiveWear::explain(int httpStatus, const QString& fallback, bool capeOnly)
{
    switch (httpStatus) {
        case 400:
            return capeOnly ? tr("Minecraft did not accept that cape. Your cape was not changed.") : tr("Minecraft did not accept that skin file. Your skin was not changed.");
        case 401:
        case 403:
            return tr("Minecraft did not accept your sign-in. Open Settings, Account, sign in again and try once more.");
        case 429:
            return tr("Minecraft asked for a pause between skin changes. Wait a minute and try again.");
        case 500:
        case 502:
        case 503:
        case 504:
            return capeOnly ? tr("Minecraft's skin service is not working right now. Your cape was not changed.") : tr("Minecraft's skin service is not working right now. Your skin was not changed.");
        default:
            break;
    }
    return fallback;
}

void LiveWear::finish(bool ok, const QString& reason)
{
    if (m_done)
        return;
    m_done = true;
    emit finished(ok, reason);
}

void LiveWear::start(const WearRequest& request)
{
    m_request = request;
    m_outcome = {};
    m_done = false;
    if (!m_account || m_account->accountType() != AccountType::MSA) {
        finish(false, tr("Only a Microsoft account can change its skin."));
        return;
    }
    // The skin service wants a fresh token, so one that is missing or old is renewed first.
    if (m_account->accessToken().isEmpty() || m_account->shouldRefresh()) {
        emit stage(tr("Checking your sign-in"), 0.04);
        auto refresh = m_account->refresh();
        connect(refresh.get(), &Task::succeeded, this, [this] { send(); });
        connect(refresh.get(), &Task::failed, this, [this](const QString& reason) {
            qWarning() << "Could not renew the account before changing the skin:" << reason;
            finish(false, tr("Your Microsoft sign-in could not be renewed. Open Settings, Account, sign in again and try once more."));
        });
        connect(refresh.get(), &Task::aborted, this, [this] { finish(false, tr("The sign-in check was cancelled.")); });
        if (!refresh->isRunning())
            refresh->start();
        return;
    }
    send();
}

void LiveWear::send()
{
    const QString token = m_account->accessToken();
    const WearPlan& plan = m_request.plan;
    m_job.reset(new NetJob(tr("Change skin"), APPLICATION->network(), 1));
    // A question about trying again would be a dialog; the page says what went wrong instead.
    m_job->setAskRetry(false);
    m_addressBefore = m_account->accountData()->minecraftProfile.skin.url;
    m_skinRequest.reset();
    m_capeRequest.reset();
    if (plan.uploadSkin) {
        m_skinRequest = makeSkinUploadRequest(token, m_request.skinPath, plan.variant);
        m_job->addNetAction(m_skinRequest);
    }
    if (plan.changeCape) {
        m_capeRequest = makeCapeChangeRequest(token, plan.capeId);
        m_job->addNetAction(m_capeRequest);
    }

    const QString first = plan.uploadSkin ? tr("Uploading skin") : plan.capeId.isEmpty() ? tr("Removing cape") : tr("Setting cape");
    const QString second = plan.capeId.isEmpty() ? tr("Removing cape") : tr("Setting cape");
    const bool both = plan.uploadSkin && plan.changeCape;
    emit stage(first, 0.1);
    connect(m_job.get(), &Task::progress, this, [this, first, second, both](qint64 current, qint64 total) {
        const double done = total > 0 ? qBound(0.0, double(current) / double(total), 1.0) : 0.0;
        emit stage(both && done >= 0.5 ? second : first, 0.1 + done * 0.75);
    });
    connect(m_job.get(), &Task::succeeded, this, [this] { answered({}); });
    connect(m_job.get(), &Task::failed, this, [this](const QString& reason) {
        int status = 0;
        for (Net::Request* action : m_job->getFailedActions()) {
            status = action->replyStatusCode();
            if (status > 0)
                break;
        }
        qWarning() << "The skin request failed:" << status << reason;
        const bool capeOnly = !m_request.plan.uploadSkin;
        answered(explain(status,
                         capeOnly ? tr("Minecraft's skin service could not be reached. Check your connection. Your cape was not changed.")
                                  : tr("Minecraft's skin service could not be reached. Check your connection. Your skin was not changed."),
                         capeOnly));
    });
    connect(m_job.get(), &Task::aborted, this, [this] { finish(false, tr("The skin change was cancelled.")); });
    m_job->start();
}

void LiveWear::answered(const QString& reason)
{
    m_outcome.skinOn = m_skinRequest && m_skinRequest->wasSuccessful();
    m_outcome.capeOn = m_capeRequest && m_capeRequest->wasSuccessful();
    for (Net::Request* action : m_job->getFailedActions()) {
        // It may have arrived all the same, unless there was nobody to send it to.
        const auto error = action->error();
        if (action->replyStatusCode() == 0 && error != QNetworkReply::HostNotFoundError && error != QNetworkReply::ConnectionRefusedError)
            m_outcome.unsure = true;
    }
    if (!m_outcome.skinOn && !m_outcome.capeOn && !m_outcome.unsure) {
        finish(false, reason);
        return;
    }
    // Ask for the profile again, so the skin and cape on the account are the new ones. One that is being fetched
    // already may have been read before the change, so that one is let finish first.
    emit stage(tr("Confirming with Minecraft"), 0.88);
    if (auto running = m_account->currentTask())
        connect(running.get(), &Task::finished, this, [this, reason] { confirm(reason); });
    else
        confirm(reason);
}

void LiveWear::confirm(const QString& reason)
{
    auto refresh = m_account->refresh();
    connect(refresh.get(), &Task::succeeded, this, [this] { m_outcome.confirmed = true; });
    connect(refresh.get(), &Task::finished, this, [this, reason] { settled(reason); });
    if (!refresh->isRunning())
        refresh->start();
}

void LiveWear::settled(const QString& reason)
{
    const WearPlan& plan = m_request.plan;
    MinecraftProfile& profile = m_account->accountData()->minecraftProfile;
    if (m_outcome.confirmed && m_outcome.unsure) {
        // What got no answer is on the account when the account says so.
        m_outcome.unsure = false;
        if (plan.uploadSkin && !profile.skin.url.isEmpty() && profile.skin.url != m_addressBefore)
            m_outcome.skinOn = true;
        if (plan.changeCape && profile.currentCape == plan.capeId)
            m_outcome.capeOn = true;
    }
    m_outcome.address = settle(profile, m_request, m_outcome, m_addressBefore);

    const bool skinMissing = plan.uploadSkin && !m_outcome.skinOn;
    const bool capeMissing = plan.changeCape && !m_outcome.capeOn;
    if (!skinMissing && !capeMissing)
        finish(true, QString());
    else if (m_outcome.unsure)
        finish(false, tr("Minecraft's skin service did not answer. Check your connection and try again."));
    else if (m_outcome.skinOn)
        finish(false, tr("Your skin was changed, but the cape was not."));
    else if (m_outcome.capeOn)
        finish(false, tr("Your cape was changed, but the skin was not."));
    else
        finish(false, reason);
}

RecordingWear::RecordingWear(QObject* parent) : WearTransport(parent)
{
    m_timer.setInterval(90);
    connect(&m_timer, &QTimer::timeout, this, [this] { step(); });
}

void RecordingWear::failNext(const QString& reason)
{
    m_failNext = true;
    m_failNextReason = reason;
}

void RecordingWear::start(const WearRequest& request)
{
    m_sent.append(request);
    m_outcome = {};
    m_stages.clear();
    if (request.plan.uploadSkin)
        m_stages << tr("Uploading skin");
    if (request.plan.changeCape)
        m_stages << (request.plan.capeId.isEmpty() ? tr("Removing cape") : tr("Setting cape"));
    if (m_stages.isEmpty())
        m_stages << tr("Updating");
    m_tick = 0;
    m_failing = m_failNext;
    m_failure = m_failNextReason.isEmpty() ? tr("Minecraft's skin service did not answer. Your skin was not changed.") : m_failNextReason;
    m_failNext = false;
    m_failNextReason.clear();
    emit stage(m_stages.first(), 0);
    m_timer.start();
}

void RecordingWear::step()
{
    m_tick++;
    const double progress = qMin(1.0, double(m_tick) / Ticks);
    if (m_failing && m_tick >= Ticks * 3 / 4) {
        m_timer.stop();
        emit finished(false, m_failure);
        return;
    }
    const int at = qMin(int(m_stages.size()) - 1, int(progress * double(m_stages.size())));
    emit stage(m_stages.at(at), progress);
    if (m_tick >= Ticks) {
        m_timer.stop();
        m_outcome.skinOn = m_sent.constLast().plan.uploadSkin;
        m_outcome.capeOn = m_sent.constLast().plan.changeCape;
        emit finished(true, QString());
    }
}

}  // namespace Wardrobe
