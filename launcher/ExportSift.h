// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFileInfoList>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

#include <atomic>
#include <memory>

#include "MMCZip.h"
#include "SecretScan.h"
#include "tasks/Task.h"

namespace PrivateServers {
class Store;
}

// The last look at the files of an export before they are written: what may hold something private is held back, and
// no server the person keeps private goes along. Every way an instance leaves the PC as a file goes through here.
namespace ExportSift {

struct Ask {
    // The folder the paths are relative to: the instance, or its game folder for a pack.
    QString root;
    // What the export leaves out anyway, asked the way the export tasks ask: true leaves a file out. Asked on a worker
    // and maybe after a window is gone, so it has to bring along all it needs.
    MMCZip::FilterFileFunction excluded;
    // Files the export writes itself in place of the ones there, so what they hold does not travel.
    QSet<QString> made;
    // Files that may hold something private and go in all the same, because the person said so.
    QSet<QString> included;
    // For tests; the launcher's own list when empty.
    const PrivateServers::Store* servers = nullptr;
};

struct Answer {
    // False when the folder could not be read.
    bool listed = false;
    bool cancelled = false;
    // What goes in as it is.
    QFileInfoList files;
    // What goes in with these bytes instead of its own.
    QHash<QString, QByteArray> instead;
    // Everything that was found, also what was included.
    SecretScan::Result secrets;
    // Found and not included.
    QHash<QString, QFileInfo> held;
    // Left out because it is about a server that is kept private.
    QStringList serverFiles;

    // Puts files that were held back in after all.
    void include(const QSet<QString>& paths);
    // For an export task that lists the files itself: the filter it was given, and what this holds back or replaces.
    MMCZip::FilterFileFunction filter(const Ask& ask) const;
};

// Reads the disk; for a worker.
Answer sift(const Ask& ask, const std::atomic_bool* cancel = nullptr, SecretScan::Memory* memory = nullptr);

// The same on a worker, for a window: with a word about what it does, and a way to stop it.
class SiftTask : public Task {
    Q_OBJECT
   public:
    explicit SiftTask(Ask ask, std::shared_ptr<SecretScan::Memory> memory = nullptr);
    ~SiftTask() override { m_cancel->store(true); }

    const Answer& answer() const { return m_answer; }
    Answer takeAnswer() { return std::move(m_answer); }
    const Ask& ask() const { return m_ask; }

   public slots:
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    Ask m_ask;
    std::shared_ptr<SecretScan::Memory> m_memory;
    std::shared_ptr<std::atomic_bool> m_cancel = std::make_shared<std::atomic_bool>(false);
    Answer m_answer;
};

}  // namespace ExportSift
