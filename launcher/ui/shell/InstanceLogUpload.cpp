// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceLogUpload.h"

#include <QFutureWatcher>
#include <QUrl>
#include <QtConcurrentRun>

#include "Application.h"
#include "launch/LaunchTask.h"
#include "minecraft/auth/AccountList.h"
#include "net/PasteUpload.h"
#include "settings/SettingsObject.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

QHash<QString, LogUpload::Link> LogUpload::s_links;

namespace {

PasteUpload::Type pasteType()
{
    const PasteUpload::Type type(APPLICATION->settings()->get("PastebinType").toInt());
    return type.isValid() ? type : PasteUpload::Type(PasteUpload::Type::Mclogs);
}

QString keyOf(const QString& instanceId, const QString& log)
{
    return instanceId + QLatin1Char('\n') + log;
}

}  // namespace

LogUpload::LogUpload(QObject* parent) : QObject(parent) {}

QString LogUpload::base()
{
    const QString custom = APPLICATION->settings()->get("PastebinCustomAPIBase").toString().trimmed();
    return custom.isEmpty() ? pasteType().defaultBase() : custom;
}

QString LogUpload::host()
{
    const QString name = QUrl(base()).host();
    // The API lives on its own host; people know the service by its site.
    return name == QLatin1String("api.mclo.gs") ? QStringLiteral("mclo.gs") : name;
}

LogScrub::Known LogUpload::known()
{
    LogScrub::Known known = LogScrub::ofThisPc();
    if (AccountList* accounts = APPLICATION->accounts()) {
        for (int i = 0; i < accounts->count(); i++) {
            known.names.append(accounts->at(i)->profileName());
            known.ids.append(accounts->at(i)->profileId());
            known.secrets.append(accounts->at(i)->accessToken());
        }
    }
    return known;
}

QString LogUpload::prepared(const QString& text)
{
    // mclo.gs keeps 25,000 lines; the others take what they are given.
    return LogScrub::fit(LogScrub::scrub(text, known()), pasteType() == PasteUpload::Type::Mclogs ? 25000 : 0);
}

LogUpload::Link LogUpload::linkOf(const QString& instanceId, const QString& log, LaunchTask* run)
{
    const Link link = s_links.value(keyOf(instanceId, log));
    // The run before is gone by the time the next one is there, which leaves a null pointer behind.
    return link.run.data() == run ? link : Link();
}

void LogUpload::keep(const QString& instanceId, const QString& log, const Link& link)
{
    s_links.insert(keyOf(instanceId, log), link);
}

QString LogUpload::linkOfEnd(const QString& instanceId, LaunchTask* run)
{
    for (const QString& log : { QString(), QStringLiteral("logs/latest.log") }) {
        const Link link = linkOf(instanceId, log, run);
        if (link.over && !link.address.isEmpty())
            return link.address;
    }
    return {};
}

void LogUpload::start(const QString& text, const QString& instanceId, const QString& log, LaunchTask* run, qint64 lines, bool over)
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
    m_running = true;
    // Taking names and tokens out of a long log takes a moment; the window is not made to wait for it.
    const int keep = pasteType() == PasteUpload::Type::Mclogs ? 25000 : 0;
    Link link;
    link.run = run;
    link.lines = lines;
    link.over = over;
    auto* preparing = new QFutureWatcher<QString>(this);
    connect(preparing, &QFutureWatcher<QString>::finished, this, [this, preparing, instanceId, log, link] {
        preparing->deleteLater();
        send(preparing->result(), instanceId, log, link);
    });
    preparing->setFuture(QtConcurrent::run([text, keep, who = known()] { return LogScrub::fit(LogScrub::scrub(text, who), keep); }));
}

void LogUpload::send(const QString& text, const QString& instanceId, const QString& log, const Link& link)
{
    auto [paste, pasteLink] = pasteType().make(text, base());
    // The last job is let go here, not from inside its own signal.
    m_job = NetJob::Ptr(new NetJob(QStringLiteral("Log upload"), APPLICATION->network()));
    m_job->addNetAction(paste);
    connect(m_job.get(), &Task::succeeded, this, [this, pasteLink, instanceId, log, link] {
        Link made = link;
        made.address = *pasteLink;
        m_running = false;
        if (made.address.isEmpty()) {
            emit finished(QString(), tr("The service answered without a link."));
            return;
        }
        keep(instanceId, log, made);
        emit finished(made.address, QString());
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
