#include "JVisualVM.h"

#include <QDir>
#include <QStandardPaths>

#include "BaseInstance.h"
#include "launch/LaunchTask.h"
#include "settings/SettingsObject.h"

class JVisualVM : public BaseProfiler {
    Q_OBJECT
   public:
    JVisualVM(SettingsObject* settings, BaseInstance* instance, QObject* parent = 0);

   private slots:
    void profilerStarted();
    void profilerFinished(int exit, QProcess::ExitStatus status);

   protected:
    void beginProfilingImpl(LaunchTask* process);
};

JVisualVM::JVisualVM(SettingsObject* settings, BaseInstance* instance, QObject* parent) : BaseProfiler(settings, instance, parent) {}

void JVisualVM::profilerStarted()
{
    emit readyToLaunch(tr("VisualVM started"));
}

void JVisualVM::profilerFinished([[maybe_unused]] int exit, QProcess::ExitStatus status)
{
    if (status == QProcess::CrashExit) {
        emit abortLaunch(tr("Profiler aborted"));
    }
    if (m_profilerProcess) {
        m_profilerProcess->deleteLater();
        m_profilerProcess = nullptr;
    }
}

void JVisualVM::beginProfilingImpl(LaunchTask* process)
{
    auto* profiler = new QProcess(this);
    QStringList profilerArgs = { "--openpid", QString::number(process->pid()) };
    auto programPath = JVisualVMFactory::path(globalSettings);

    profiler->setArguments(profilerArgs);
    profiler->setProgram(programPath);

    connect(profiler, &QProcess::started, this, &JVisualVM::profilerStarted);
    connect(profiler, &QProcess::finished, this, &JVisualVM::profilerFinished);

    m_profilerProcess = profiler;
    m_profilerProcess->start();
}

QString JVisualVMFactory::path(SettingsObject* settings)
{
    const QString chosen = settings->get("JVisualVMPath").toString();
    if (!chosen.isEmpty())
        return chosen;
    const QString found = QStandardPaths::findExecutable("jvisualvm");
    return found.isEmpty() ? QStandardPaths::findExecutable("visualvm") : found;
}

void JVisualVMFactory::registerSettings(SettingsObject* settings)
{
    settings->registerSetting("JVisualVMPath");
    globalSettings = settings;
}

BaseExternalTool* JVisualVMFactory::createTool(BaseInstance* instance, QObject* parent)
{
    return new JVisualVM(globalSettings, instance, parent);
}

bool JVisualVMFactory::check(QString* error)
{
    return check(JVisualVMFactory::path(globalSettings), error);
}

bool JVisualVMFactory::check(const QString& path, QString* error)
{
    if (path.isEmpty()) {
        *error = QObject::tr("Empty path");
        return false;
    }
    QFileInfo finfo(path);
    if (!finfo.isExecutable() || !finfo.fileName().contains("visualvm")) {
        *error = QObject::tr("Invalid path to VisualVM");
        return false;
    }
    return true;
}

#include "JVisualVM.moc"
