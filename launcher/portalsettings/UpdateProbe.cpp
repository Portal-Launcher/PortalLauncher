// SPDX-License-Identifier: GPL-3.0-only
#include "UpdateProbe.h"

#include <QCoreApplication>
#include <QProcessEnvironment>
#include <QTimer>

namespace PortalSettings {

namespace {

// "Version Name: 2.0.1" gives "2.0.1".
QString afterColon(const QString& line)
{
    const int at = line.indexOf(QStringLiteral(": "));
    return at < 0 ? QString() : line.mid(at + 2).trimmed();
}

}  // namespace

UpdateAnswer parseUpdateAnswer(int exitCode, const QByteArray& standardOutput, const QByteArray& standardError)
{
    UpdateAnswer answer;
    switch (exitCode) {
        case 0:
            answer.kind = UpdateAnswer::Kind::Current;
            break;
        case 100: {
            const QStringList lines = QString::fromUtf8(standardOutput).split(QLatin1Char('\n'));
            answer.kind = UpdateAnswer::Kind::Available;
            answer.versionName = afterColon(lines.value(0));
            answer.versionTag = afterColon(lines.value(1));
            answer.notes = lines.mid(3).join(QLatin1Char('\n')).trimmed();
            if (answer.versionName.isEmpty())
                answer.versionName = answer.versionTag;
            break;
        }
        default: {
            answer.kind = UpdateAnswer::Kind::Failed;
            const QString text = QString::fromUtf8(standardError).trimmed();
            answer.error = text.isEmpty() ? QCoreApplication::translate("PortalSettings::UpdateProbe", "The updater stopped with code %1.").arg(exitCode) : text;
            break;
        }
    }
    return answer;
}

UpdateProbe::UpdateProbe(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<PortalSettings::UpdateAnswer>();
}

UpdateProbe::~UpdateProbe()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->deleteLater();
    }
}

void UpdateProbe::done(const UpdateAnswer& answer)
{
    if (m_process) {
        m_process->deleteLater();
        m_process = nullptr;
    }
    emit finished(answer);
}

void UpdateProbe::start(const QString& program, const QString& dataDir, bool beta, int timeoutMs)
{
    if (m_process)
        return;
    m_timedOut = false;

    auto* process = new QProcess(this);
    m_process = process;
#ifdef Q_OS_WIN
    // Without this Windows asks for permission to elevate the updater.
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("__COMPAT_LAYER"), QStringLiteral("RUNASINVOKER"));
    process->setProcessEnvironment(env);
#endif

    connect(process, &QProcess::finished, this, [this, process](int exitCode, QProcess::ExitStatus status) {
        if (process != m_process)
            return;
        if (m_timedOut) {
            UpdateAnswer answer;
            answer.error = tr("The update server did not answer in time.");
            done(answer);
        } else if (status != QProcess::NormalExit) {
            UpdateAnswer answer;
            answer.error = tr("The updater stopped unexpectedly.");
            done(answer);
        } else {
            done(parseUpdateAnswer(exitCode, process->readAllStandardOutput(), process->readAllStandardError()));
        }
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (process != m_process || error != QProcess::FailedToStart)
            return;
        UpdateAnswer answer;
        answer.error = tr("The updater could not be started: %1").arg(process->errorString());
        done(answer);
    });
    QTimer::singleShot(timeoutMs, process, [this, process] {
        if (process == m_process && process->state() != QProcess::NotRunning) {
            m_timedOut = true;
            process->kill();
        }
    });

    QStringList args = { QStringLiteral("--check-only"), QStringLiteral("--dir"), dataDir };
    if (beta)
        args.append(QStringLiteral("--pre-release"));
    process->start(program, args);
}

}  // namespace PortalSettings
