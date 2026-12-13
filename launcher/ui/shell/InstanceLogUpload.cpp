// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceLogUpload.h"

#include <QUrl>

#include "Application.h"
#include "crashfix/LogScrub.h"
#include "minecraft/auth/AccountList.h"
#include "net/PasteUpload.h"
#include "settings/SettingsObject.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

QHash<QString, QString> LogUpload::s_links;

namespace {

PasteUpload::PasteType pasteType()
{
    const int type = APPLICATION->settings()->get("PastebinType").toInt();
    return type >= PasteUpload::First && type <= PasteUpload::Last ? static_cast<PasteUpload::PasteType>(type) : PasteUpload::Mclogs;
}

}  // namespace

LogUpload::LogUpload(QObject* parent) : QObject(parent) {}

QString LogUpload::base()
{
    const QString custom = APPLICATION->settings()->get("PastebinCustomAPIBase").toString().trimmed();
    return custom.isEmpty() ? PasteUpload::PasteTypes.at(pasteType()).defaultBase : custom;
}

QString LogUpload::host()
{
    const QString name = QUrl(base()).host();
    // The API lives on its own host; people know the service by its site.
    return name == QLatin1String("api.mclo.gs") ? QStringLiteral("mclo.gs") : name;
}

QString LogUpload::prepared(const QString& text)
{
    LogScrub::Known known;
    if (AccountList* accounts = APPLICATION->accounts()) {
        for (int i = 0; i < accounts->count(); i++) {
            known.names.append(accounts->at(i)->profileName());
            known.ids.append(accounts->at(i)->profileId());
        }
    }
    known.people = { qEnvironmentVariable("USERNAME"), qEnvironmentVariable("USER"), qEnvironmentVariable("COMPUTERNAME") };
    // mclo.gs keeps 25,000 lines; the others take what they are given.
    return LogScrub::fit(LogScrub::scrub(text, known), pasteType() == PasteUpload::Mclogs ? 25000 : 0);
}

void LogUpload::start(const QString& text, const QString& instanceId)
{
    if (m_running)
        return;
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run never sends a log anywhere but the stand-in on this PC.
    const QString to = QUrl(base()).host();
    if (UiDriver::requested() && to != QLatin1String("127.0.0.1") && to != QLatin1String("localhost")) {
        emit finished(QString(), tr("A scripted run only uploads to a stand-in on this PC."));
        return;
    }
#endif
    auto* paste = new PasteUpload(prepared(text), base(), pasteType());
    m_running = true;
    // The last job is let go here, not from inside its own signal.
    m_job = NetJob::Ptr(new NetJob(QStringLiteral("Log upload"), APPLICATION->network()));
    m_job->addNetAction(Net::NetRequest::Ptr(paste));
    connect(m_job.get(), &Task::succeeded, this, [this, paste, instanceId] {
        const QString link = paste->pasteLink();
        m_running = false;
        if (link.isEmpty()) {
            emit finished(QString(), tr("The service answered without a link."));
            return;
        }
        s_links.insert(instanceId, link);
        emit finished(link, QString());
    });
    connect(m_job.get(), &Task::failed, this, [this](const QString& reason) {
        m_running = false;
        emit finished(QString(), reason);
    });
    connect(m_job.get(), &Task::aborted, this, [this] {
        m_running = false;
        emit finished(QString(), tr("The upload was stopped."));
    });
    m_job->start();
}

}  // namespace Portal
