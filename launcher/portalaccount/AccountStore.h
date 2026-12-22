// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDeadlineTimer>
#include <QJsonObject>
#include <QSet>
#include <QString>

#include <memory>
#include <optional>

#include "KeptFile.h"

// Where the sign-ins to Portal are kept, one for each Minecraft account on this PC. On Windows the
// tokens are sealed for the Windows user, so a copied launcher folder signs nobody in elsewhere.
// On the other systems only the file's owner can read it.
//
// A file that is there and cannot be read just now is not an empty one: it is asked for again until it can, nothing is
// written over it, and what was noted meanwhile goes on top of what it says. A write that fails is tried again.
namespace PortalAccount {

class AccountStore {
   public:
    explicit AccountStore(const QString& path);
    ~AccountStore();
    AccountStore(const AccountStore&) = delete;
    AccountStore& operator=(const AccountStore&) = delete;

    QString token(const QString& profileId) const;
    // An empty token forgets the sign-in.
    void setToken(const QString& profileId, const QString& token);

    // Small things kept beside it: when this account last checked in, whether something was asked once.
    QJsonValue note(const QString& profileId, const QString& key) const;
    // Notes are written a moment later, together: many change in a row, and each write waits for the disk.
    void setNote(const QString& profileId, const QString& key, const QJsonValue& value);
    // Writes now what is still waiting.
    void flush();

   private:
    // What the file says goes under what is here. False when it makes no sense.
    bool takeIn(const QByteArray& data) const;
    // One more look at a file that could not be read before.
    void lookAgain() const;
    void saveSoon(int wait = 1500);
    // What to write, or nothing when there is nothing or the file is still not to be read; then it is planned again.
    std::optional<QByteArray> toWrite();
    void notWritten();
    // The planned write: put into words here, written on a worker so the window never waits for the disk.
    void flushAside();
    struct Writer;

    // Reading late is still only reading, so asking for something may do it.
    mutable KeptFile m_file;
    mutable QJsonObject m_all;
    // "<account>/<note>" taken off while the file could not be read: what it says of them is over.
    QSet<QString> m_takenOff;
    // Since when writing has been refused.
    std::optional<QDeadlineTimer> m_refused;
    bool m_dirty = false;
    bool m_planned = false;
    // Gone with the box, so a write planned for later knows not to happen.
    std::shared_ptr<int> m_life = std::make_shared<int>(0);
    // One write at a time, and never an older one over a newer one. Shared with the writes still on their way.
    std::shared_ptr<Writer> m_writer;
    quint64 m_written = 0;
};

}  // namespace PortalAccount
