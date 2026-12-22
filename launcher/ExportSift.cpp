// SPDX-License-Identifier: GPL-3.0-only
#include "ExportSift.h"

#include <QCoreApplication>
#include <QDir>
#include <QPointer>
#include <QtConcurrentRun>

#include <utility>

#include "PrivateServers.h"

namespace ExportSift {

void Answer::include(const QSet<QString>& paths)
{
    for (const QString& path : paths) {
        const auto at = held.find(path);
        if (at == held.end())
            continue;
        files.append(*at);
        held.erase(at);
    }
}

MMCZip::FilterFileFunction Answer::filter(const Ask& ask) const
{
    QSet<QString> away(serverFiles.begin(), serverFiles.end());
    for (auto it = held.cbegin(); it != held.cend(); ++it)
        away.insert(it.key());
    for (auto it = instead.cbegin(); it != instead.cend(); ++it)
        away.insert(it.key());
    return [away, root = QDir(ask.root), excluded = ask.excluded](const QFileInfo& file) {
        return (excluded && excluded(file)) || away.contains(root.relativeFilePath(file.absoluteFilePath()));
    };
}

Answer sift(const Ask& ask, const std::atomic_bool* cancel, SecretScan::Memory* memory)
{
    Answer answer;
    const auto stopped = [cancel] { return cancel && cancel->load(); };
    const QDir root(ask.root);
    // An instance that was never started has no game folder yet: a pack with nothing in it.
    if (!root.exists()) {
        answer.listed = true;
        return answer;
    }
    QFileInfoList all;
    answer.listed = MMCZip::collectFileListRecursively(ask.root, nullptr, &all, [&ask, &stopped](const QFileInfo& file) {
        return stopped() || (ask.excluded && ask.excluded(file));
    });
    if (stopped()) {
        answer.cancelled = true;
        return answer;
    }
    if (!answer.listed)
        return answer;

    const PrivateServers::Store& servers = ask.servers ? *ask.servers : PrivateServers::Store::get();
    QList<SecretScan::File> toRead;
    QHash<QString, QFileInfo> byPath;
    for (const QFileInfo& file : std::as_const(all)) {
        if (stopped()) {
            answer.cancelled = true;
            return answer;
        }
        const QString path = root.relativeFilePath(file.absoluteFilePath());
        if (ask.made.contains(path)) {
            answer.files.append(file);
            continue;
        }
        QByteArray instead;
        switch (PrivateServers::travel(path, file.absoluteFilePath(), &instead, servers)) {
            case PrivateServers::Travel::LeftOut:
                answer.serverFiles.append(path);
                continue;
            case PrivateServers::Travel::Instead:
                answer.instead.insert(path, instead);
                continue;
            case PrivateServers::Travel::AsItIs:
                break;
        }
        toRead.append({ path, file.absoluteFilePath() });
        byPath.insert(path, file);
        answer.files.append(file);
    }

    answer.secrets = SecretScan::scan(toRead, cancel, memory);
    if (answer.secrets.cancelled) {
        answer.cancelled = true;
        return answer;
    }
    QSet<QString> away;
    for (const SecretScan::Found& found : std::as_const(answer.secrets.found)) {
        if (ask.included.contains(found.path))
            continue;
        const QFileInfo file = byPath.value(found.path);
        answer.held.insert(found.path, file);
        away.insert(file.absoluteFilePath());
    }
    if (!away.isEmpty())
        answer.files.removeIf([&away](const QFileInfo& file) { return away.contains(file.absoluteFilePath()); });
    return answer;
}

SiftTask::SiftTask(Ask ask, std::shared_ptr<SecretScan::Memory> memory) : m_ask(std::move(ask)), m_memory(std::move(memory))
{
    setAbortable(true);
}

bool SiftTask::abort()
{
    // The worker stops at the next file, and what it says then is not listened to any more.
    m_cancel->store(true);
    if (isRunning())
        emitAborted();
    return true;
}

void SiftTask::executeTask()
{
    setStatus(tr("Looking for private files"));
    setProgress(0, 0);
    QPointer<SiftTask> self(this);
    (void)QtConcurrent::run([self, ask = m_ask, memory = m_memory, cancel = m_cancel] {
        auto answer = std::make_shared<Answer>(sift(ask, cancel.get(), memory.get()));
        QMetaObject::invokeMethod(
            qApp,
            [self, answer] {
                if (!self || !self->isRunning())
                    return;
                self->m_answer = std::move(*answer);
                self->emitSucceeded();
            },
            Qt::QueuedConnection);
    });
}

}  // namespace ExportSift
