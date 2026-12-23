// SPDX-License-Identifier: GPL-3.0-only
#include "KeeperHost.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSysInfo>

#include "Application.h"
#include "BuildConfig.h"
#include "GoogleDrive.h"
#include "InstanceList.h"
#include "KeptFile.h"
#include "Service.h"
#include "Worlds.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/RuntimeLaunch.h"
#include "minecraft/WorldModList.h"
#include "settings/SettingsObject.h"

namespace PortalAccount {

namespace {
// The Google Drive of each Portal account that was ever connected here.
QJsonObject kept()
{
    return QJsonDocument::fromJson(APPLICATION->settings()->get("GoogleDrive").toString().toUtf8()).object();
}
void keep(const QJsonObject& all)
{
    APPLICATION->settings()->set("GoogleDrive", all.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(all).toJson(QJsonDocument::Compact)));
}
}  // namespace

void forgetDriveOf(const QString& account)
{
    QJsonObject all = kept();
    if (!all.contains(account))
        return;
    all.remove(account);
    keep(all);
}

LauncherHost::LauncherHost(QObject* parent) : KeeperHost(parent)
{
    Service* service = Service::get();
    GoogleDrive::Project project;
    project.client = BuildConfig.GOOGLE_DRIVE_CLIENT_ID;
    project.secret = BuildConfig.GOOGLE_DRIVE_CLIENT_SECRET;
    project.key = BuildConfig.GOOGLE_DRIVE_API_KEY;
    m_driveOf = account();
    m_drive = new GoogleDrive(APPLICATION->network(), project,
                              { [this] { return QJsonDocument(kept().value(m_driveOf).toObject()).toJson(QJsonDocument::Compact); },
                                [this](const QByteArray& bytes) {
                                    if (m_driveOf.isEmpty())
                                        return;
                                    QJsonObject all = kept();
                                    if (bytes.isEmpty())
                                        all.remove(m_driveOf);
                                    else
                                        all.insert(m_driveOf, QJsonDocument::fromJson(bytes).object());
                                    keep(all);
                                } },
                              this);
    connect(service, &Service::stateChanged, this, [this] {
        // Everybody who plays on this PC has a Drive of their own.
        if (const QString now = account(); now != m_driveOf) {
            m_driveOf = now;
            m_drive->reload();
        }
        emit accountChanged();
    });
    connect(service, &Service::accountDropped, this, [this](const QString& id) {
        if (id == m_driveOf)
            m_drive->reload();
    });
    connect(service, &Service::lineChanged, this, &KeeperHost::lineChanged);
    connect(service, &Service::heard, this, &KeeperHost::heard);
}

// Known also without a connection: the worlds that are here are this player's either way.
QString LauncherHost::account() const
{
    const Service* service = Service::get();
    return service->signedIn() || service->expected() ? service->id() : QString();
}

// Another one on every PC, also when Portal's folder was copied from one to the next, and it says nothing about the PC.
QString LauncherHost::device() const
{
    if (!m_device.isEmpty())
        return m_device;
    const QString path = RuntimeLaunch::dataDir(QStringLiteral("shared-worlds")) + QStringLiteral("/device");
    KeptFile::State state = KeptFile::State::NotRead;
    QByteArray own = KeptFile::bytesOf(path, &state).value_or(QByteArray());
    if (own.size() != 32) {
        own.resize(32);
        QRandomGenerator::system()->generate(reinterpret_cast<quint32*>(own.data()), reinterpret_cast<quint32*>(own.data() + own.size()));
        // One that can't be read right now is not written over; this run then has a name of its own.
        if (state != KeptFile::State::Unreadable) {
            QDir().mkpath(QFileInfo(path).path());
            KeptFile::save(path, own);
        }
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(own);
    hash.addData(QSysInfo::machineUniqueId());
    m_device = QString::fromLatin1(hash.result().toHex().first(32));
    return m_device;
}

bool LauncherHost::online() const
{
    return Service::get()->online();
}

bool LauncherHost::offered() const
{
    return Service::get()->keepsWorlds();
}

void LauncherHost::ask(QObject* ctx, const QJsonObject& message, const Callback& then)
{
    Service::get()->ask(ctx, message, then);
}

QString LauncherHost::notes() const
{
    return RuntimeLaunch::dataDir(QStringLiteral("shared-worlds/")) + Service::get()->id();
}

QList<KeeperHost::Instance> LauncherHost::instances() const
{
    QList<Instance> out;
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); i++) {
        if (auto* one = dynamic_cast<MinecraftInstance*>(list->at(i)))
            out.append({ one->id(), one->instanceRoot(), one->gameRoot(), one->isRunning() });
    }
    return out;
}

Game LauncherHost::gameOf(const QString& instanceId) const
{
    return PortalAccount::gameOf(APPLICATION->instances()->getInstanceById(instanceId));
}

std::function<WorldNeeds()> LauncherHost::needsOf(const QString& instanceId) const
{
    auto* minecraft = dynamic_cast<MinecraftInstance*>(APPLICATION->instances()->getInstanceById(instanceId));
    if (!minecraft)
        return [] { return WorldNeeds{}; };
    WorldModList::Of of;
    of.modsFolder = minecraft->modsRoot();
    of.loader = RuntimeLaunch::loaderOf(minecraft, &of.loaderVersion, &of.minecraft);
    return [of, game = minecraft->gameRoot()] { return WorldNeeds{ WorldModList::read(of), rulesOf(game) }; };
}

bool LauncherHost::playing() const
{
    return !Service::get()->playingInstance().isEmpty();
}

bool LauncherHost::told() const
{
    return Worlds::toldDirect();
}

Keeper* Keeper::get()
{
    static Keeper* one = [] {
        auto* made = new Keeper(new LauncherHost(qApp), qApp);
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, made, &Keeper::stop);
        return made;
    }();
    return one;
}

}  // namespace PortalAccount
