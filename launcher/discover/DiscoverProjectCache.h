// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>

// What Discover has seen of projects, kept between runs so a page that was
// opened before opens at once the next time. The sites' own answers are kept
// (a project, its version list, who made it), packed, one file for each part,
// and the oldest are removed when the folder grows past its cap. Files only:
// every call may run on any thread.
namespace Discovery {

class ProjectCache {
   public:
    // 48 MiB holds a few hundred projects with long version lists.
    static constexpr qint64 kDefaultCap = 48LL * 1024 * 1024;

    explicit ProjectCache(const QString& folder, qint64 capBytes = kDefaultCap);

    // The answer kept for one part of one project; empty when there is none or
    // the file cannot be read back. `savedAt` is when it was written, in milliseconds.
    QByteArray read(const QString& key, const QString& part, qint64* savedAt = nullptr) const;
    // Keeps an answer. False when the very same answer is already kept, and
    // then nothing is written: the caller knows what it shows is still true.
    bool store(const QString& key, const QString& part, const QByteArray& body) const;
    // Removes the copies written longest ago until the folder is under its cap
    // again. Returns how many bytes it holds afterwards.
    qint64 trim() const;
    // How many bytes are kept right now.
    qint64 size() const;

    QString fileFor(const QString& key, const QString& part) const;
    QString folder() const { return m_folder; }
    qint64 cap() const { return m_cap; }

   private:
    QString m_folder;
    qint64 m_cap;
};

}  // namespace Discovery
