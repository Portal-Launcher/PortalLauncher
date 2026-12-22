// SPDX-License-Identifier: GPL-3.0-only
#include "AppImageFile.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <cstdio>

#ifdef Q_OS_UNIX
#include <signal.h>
#include <unistd.h>
#endif

AppImageFile::AppImageFile(const QString& appImage, const QString& tool, const QString& parts, const QString& sha256, QObject* parent)
    : QObject(parent), m_tool(tool), m_parts(parts), m_sha256(sha256)
{
    // Of a link to the AppImage, the file it leads to changes, not the link.
    const QString real = QFileInfo(appImage).canonicalFilePath();
    m_image = real.isEmpty() ? appImage : real;
    m_copy = m_image + QStringLiteral(".new");

    m_process.setProcessChannelMode(QProcess::MergedChannels);
#ifdef Q_OS_UNIX
    // The tool runs as a child of what unpacks it. A group of their own lets cancel() end both.
    m_process.setChildProcessModifier([] { ::setpgid(0, 0); });
#endif
    connect(&m_process, &QProcess::readyRead, this, [this] {
        m_said += m_process.readAll();
        static const QRegularExpression s_percent(QStringLiteral("([0-9]+)(?:\\.[0-9]+)?% done"));
        auto all = s_percent.globalMatch(QString::fromUtf8(m_said.right(400)));
        while (all.hasNext())
            emit progress(std::min(all.next().captured(1).toInt(), 99));
    });
    connect(&m_process, &QProcess::finished, this, &AppImageFile::toolEnded);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            toolEnded();
    });
}

AppImageFile::~AppImageFile()
{
    m_process.disconnect(this);
    killTool();
    if (!m_over)
        QFile::remove(m_copy);
}

QProcessEnvironment AppImageFile::cleanEnvironment()
{
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const char* const mine : { "APPDIR", "APPIMAGE", "ARGV0", "OWD", "LD_LIBRARY_PATH", "LD_PRELOAD" })
        environment.remove(QString::fromLatin1(mine));
    return environment;
}

void AppImageFile::start()
{
    // A later turn of the event loop, so that who called can wait for `ended` first.
    QTimer::singleShot(0, this, [this] {
        if (m_cancelled)
            return finish(End::Cancelled);
        QFile::remove(m_copy);  // left by a computer that went off half way
        if (!m_unpacked.isValid() || !QFile::copy(m_image, m_copy))
            return finish(End::NoPlace);
        auto environment = cleanEnvironment();
        // An AppImage inside an AppImage: unpacked, it needs nothing from the system.
        environment.insert(QStringLiteral("APPIMAGE_EXTRACT_AND_RUN"), QStringLiteral("1"));
        environment.insert(QStringLiteral("TMPDIR"), m_unpacked.path());
        m_process.setProcessEnvironment(environment);
        m_process.start(m_tool, { QStringLiteral("--overwrite"), QStringLiteral("--update-info"), QStringLiteral("zsync|") + m_parts, m_copy });
    });
}

void AppImageFile::cancel()
{
    m_cancelled = true;
    killTool();
}

void AppImageFile::killTool()
{
    if (m_process.state() == QProcess::NotRunning)
        return;
#ifdef Q_OS_UNIX
    if (const qint64 pid = m_process.processId(); pid > 0)
        ::killpg(static_cast<pid_t>(pid), SIGKILL);
#endif
    m_process.kill();
    // Everything it could still write goes to the copy, and that is thrown away.
    m_process.waitForFinished(3000);
}

void AppImageFile::toolEnded()
{
    if (m_over)
        return;
    if (m_cancelled)
        return finish(End::Cancelled);
    if (m_process.error() == QProcess::FailedToStart || m_process.exitStatus() != QProcess::NormalExit || m_process.exitCode() != 0)
        return finish(End::NotFetched);

    QFile made(m_copy);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (m_sha256.isEmpty() || !made.open(QIODevice::ReadOnly) || !hash.addData(&made) ||
        QString::fromLatin1(hash.result().toHex()) != m_sha256.toLower())
        return finish(End::NotTheSame);
#ifdef Q_OS_UNIX
    // On the disk before it has the name, so that a power cut cannot leave half a file under it.
    ::fsync(made.handle());
#endif
    made.close();
    if (!made.setPermissions(QFile::permissions(m_image) | QFileDevice::ExeOwner | QFileDevice::ReadOwner))
        return finish(End::NoPlace);
    // rename(2) replaces in one step. QFile::rename does not replace at all.
    if (std::rename(QFile::encodeName(m_copy).constData(), QFile::encodeName(m_image).constData()) != 0)
        return finish(End::NoPlace);
    finish(End::Done);
}

void AppImageFile::finish(End how)
{
    if (m_over)
        return;
    m_over = true;
    if (how != End::Done)
        QFile::remove(m_copy);
    QFile::remove(m_copy + QStringLiteral(".zs-old"));  // the tool keeps what it wrote over
    emit ended(how);
}
