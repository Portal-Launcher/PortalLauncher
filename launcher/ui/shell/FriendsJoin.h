// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <functional>

#include "portalsocial/SocialApi.h"
#include "tasks/Task.h"

namespace Portal {

// Installs a shared pack somebody invited this account to, without a window in the way:
// accept the invite, read the pack's newest version, make the instance, then download its
// files. The same steps the older Join dialog takes; this only reports them as it goes.
class PackJoin : public QObject {
    Q_OBJECT

   public:
    // `linkId` is the id of the invite link the pack came by; empty for an invite that waits in the account's notifications.
    PackJoin(PortalSocial::SocialApi* api, const QString& packId, const QString& name, const QString& linkId, QObject* parent = nullptr);

    // Asks whether files nobody has checked may go in: the pack's name and the files.
    using Trust = std::function<bool(const QString& pack, const ModrinthShared::PackQuestion& question)>;
    void setTrust(Trust trust) { m_trust = std::move(trust); }

    void start();
    void cancel();
    // It ended because somebody stopped it, or the pack was joined already: no failure of the install.
    bool declined() const { return m_declined; }

   signals:
    // `fraction` runs from 0 to 1 over the whole install.
    void progress(const QString& stage, double fraction);
    // `instanceId` is set whenever the instance was made, even when its files did not finish.
    void finished(bool ok, const QString& error, const QString& instanceId);

   private:
    void createInstance(const QJsonObject& version);
    void download(const QString& instanceId);
    void finish(bool ok, const QString& error, const QString& instanceId = QString());
    void decline(const QString& error, const QString& instanceId = QString());
    QString existingInstance() const;

    PortalSocial::SocialApi* m_api;
    QString m_packId;
    QString m_name;
    QString m_linkId;
    Trust m_trust;
    QPointer<Task> m_task;
    bool m_cancelled = false;
    bool m_done = false;
    bool m_declined = false;
};

}  // namespace Portal
