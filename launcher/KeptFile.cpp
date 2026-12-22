// SPDX-License-Identifier: GPL-3.0-only
#include "KeptFile.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QThread>
#include <utility>

#include "SetAside.h"

namespace {
constexpr unsigned long PauseMs = 50;
// A file that still cannot be read after this long is not coming back by itself (permissions, a bad sector).
constexpr int PatienceMs = 30000;
}  // namespace

KeptFile::KeptFile(QString path, QString lost) : m_path(std::move(path)), m_lost(std::move(lost)) {}

std::optional<QByteArray> KeptFile::bytesOf(const QString& path, State* state, int tries)
{
    for (int attempt = 0; attempt < tries; attempt++) {
        if (attempt > 0)
            QThread::msleep(PauseMs);
        QFile file(path);
        if (!file.exists()) {
            *state = State::Missing;
            return {};
        }
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const qint64 size = file.size();
        QByteArray data = file.readAll();
        // Opening can work and reading fail all the same; that gives fewer bytes and no other sign.
        if (file.error() == QFileDevice::NoError && data.size() >= size) {
            *state = State::Read;
            return data;
        }
    }
    *state = State::Unreadable;
    return {};
}

std::optional<QByteArray> KeptFile::read()
{
    auto data = bytesOf(m_path, &m_state);
    if (m_state == State::Unreadable) {
        m_patience.setRemainingTime(PatienceMs);
        qWarning() << m_path << "is there but cannot be read. Nothing is written over it until it can.";
    }
    return data;
}

void KeptFile::damaged()
{
    if (SetAside::moveAside(m_path, m_lost, &m_keptAs))
        m_state = State::Missing;
    else
        m_state = SetAside::keep(m_path, m_lost, &m_keptAs) ? State::Read : State::Unreadable;
}

bool KeptFile::tryAgain(const std::function<bool(const QByteArray&)>& merge)
{
    if (m_state == State::Read)
        return true;
    if (m_state != State::Unreadable)
        m_patience.setRemainingTime(PatienceMs);
    const auto data = bytesOf(m_path, &m_state, 1);
    if (data) {
        if (!merge(*data))
            damaged();
        else
            qInfo() << m_path << "can be read again; what was changed meanwhile goes on top of it.";
    }
    return m_state != State::Unreadable;
}

bool KeptFile::ready(const std::function<bool(const QByteArray&)>& merge)
{
    if (tryAgain(merge))
        return true;
    if (!m_patience.hasExpired())
        return false;
    // It keeps its contents under another name, where they can still be saved, and the store can go on.
    if (!SetAside::moveAside(m_path, QCoreApplication::translate("KeptFile", "Portal is not able to read it and started a new one."), &m_keptAs))
        return false;
    m_state = State::Missing;
    return true;
}

void KeptFile::cleanCopies(const QString& path, const std::function<std::optional<QByteArray>(const QByteArray&)>& without)
{
    const QFileInfo file(path);
    const QDir folder = file.absoluteDir();
    const QStringList names{ file.fileName() + QStringLiteral(".bad"), file.fileName() + QStringLiteral(".*.bad") };
    for (const QString& name : folder.entryList(names, QDir::Files | QDir::Hidden)) {
        const QString copy = folder.filePath(name);
        State state = State::NotRead;
        const auto bytes = bytesOf(copy, &state);
        const auto left = bytes ? without(*bytes) : std::nullopt;
        if (left && (*left == *bytes || save(copy, *left, QFileDevice::ReadOwner | QFileDevice::WriteOwner).isEmpty()))
            continue;
        if (!QFile::remove(copy))
            qWarning() << copy << "still has a sign-in in it and could not be removed.";
    }
}

QString KeptFile::save(const QString& path, const QByteArray& data, QFileDevice::Permissions permissions, int tries)
{
    if (path.isEmpty())
        return QStringLiteral("no file name");
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return QCoreApplication::translate("KeptFile", "The folder could not be made.");
    QString why;
    for (int attempt = 0; attempt < tries; attempt++) {
        if (attempt > 0)
            QThread::msleep(PauseMs);
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size()) {
            if (permissions)
                file.setPermissions(permissions);
            if (file.commit())
                return {};
        }
        why = file.errorString();
    }
    return why.isEmpty() ? QStringLiteral("unknown error") : why;
}

QString KeptFile::write(const QByteArray& data, QFileDevice::Permissions permissions)
{
    if (m_state != State::Read && m_state != State::Missing)
        return QStringLiteral("not read yet");
    const QString why = save(m_path, data, permissions, m_refused ? 1 : 5);
    if (why.isEmpty()) {
        m_state = State::Read;
        m_refused.reset();
    } else if (!m_refused) {
        m_refused = QDeadlineTimer(PatienceMs);
    } else if (m_refused->hasExpired()) {
        SetAside::notSaved(m_path);
    }
    return why;
}

QString KeptFile::remove()
{
    if (m_state != State::Read && m_state != State::Missing)
        return QStringLiteral("not read yet");
    QFile file(m_path);
    if (file.exists() && !file.remove())
        return file.errorString();
    m_state = State::Missing;
    return {};
}
