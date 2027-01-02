// SPDX-License-Identifier: GPL-3.0-only
#include "SandboxPrepare.h"

#include <QDateTime>
#include <QDir>
#include <QtConcurrent>

#include "Application.h"
#include "FileSystem.h"
#include "launch/LaunchTask.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/RuntimeLaunch.h"
#include "sandbox/BoxSession.h"

SandboxPrepare::SandboxPrepare(LaunchTask* parent) : LaunchStep(parent), m_stop(std::make_shared<std::atomic_bool>(false))
{
    connect(&m_work, &QFutureWatcher<Sandbox::Outcome>::finished, this, &SandboxPrepare::done);
}

SandboxPrepare::~SandboxPrepare()
{
    m_stop->store(true);
}

bool SandboxPrepare::abort()
{
    m_stop->store(true);
    return true;
}

void SandboxPrepare::executeTask()
{
    auto* instance = m_parent->instance();
    auto session = instance->boxSession();
    if (!session) {
        emitSucceeded();
        return;
    }
    setStatus(tr("Preparing the sandbox"));
    m_began = QDateTime::currentMSecsSinceEpoch();
    const Sandbox::Outcome sofar = session->opened();
    if (!sofar.ok()) {
        m_work.setFuture(QtFuture::makeReadyValueFuture(sofar));
        return;
    }
    Sandbox::GameBox::Wish wish;
    wish.java = FS::ResolveExecutable(instance->settings()->get("JavaPath").toString());
    wish.arguments = session->arguments() + instance->javaArguments();
    wish.classPath = instance->getClassPath();
    wish.classPath += { APPLICATION->getJarPath("NewLaunch.jar"), APPLICATION->getJarPath("NewLaunchLegacy.jar") };
    wish.game = instance->gameRoot();
    wish.libraries = QDir(QStringLiteral("libraries")).absolutePath();
    wish.assets = QDir(QStringLiteral("assets")).absolutePath();
    wish.reads = { instance->getNativePath(), instance->getLocalLibraryPath(), instance->jarModsDir(),
                   RuntimeLaunch::dataDir(QStringLiteral("mod-layer/") + instance->id()) };
    if (auto runtime = instance->runtimeLaunch(); runtime && !runtime->switches().framesFile.isEmpty())
        wish.writes = { runtime->switches().framesFile };
    wish.allowed = Sandbox::readFolders(instance->settings()->get("SandboxFolders").toString());
    wish.secrets = session->secrets();
    m_work.setFuture(QtConcurrent::run([box = session->box(), wish, stop = m_stop]() mutable { return box.give(wish, *stop); }));
}

void SandboxPrepare::done()
{
    const Sandbox::Outcome out = m_work.result();
    if (m_stop->load()) {
        emitAborted();
        return;
    }
    if (out.ok()) {
        emit logLine(QStringLiteral("The game runs in the sandbox (%1 files looked at, %2 opened for it, %3 ms).\n")
                         .arg(out.files)
                         .arg(out.changed)
                         .arg(QDateTime::currentMSecsSinceEpoch() - m_began),
                     MessageLevel::Launcher);
        for (const QString& link : out.links)
            emit logLine(QStringLiteral("The sandbox keeps the game from where this link leads: %1\n").arg(QDir::toNativeSeparators(link)), MessageLevel::Warning);
        emitSucceeded();
        return;
    }
    emit logLine(out.words() + QLatin1Char('\n'), MessageLevel::Fatal);
    m_failFix = QStringLiteral("sandbox");
    emitFailed(out.words());
}
