// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QString>

#include <memory>

// Where the sign-ins to Portal are kept, one for each Minecraft account on this PC. On Windows the
// tokens are sealed for the Windows user, so a copied launcher folder signs nobody in elsewhere.
// On the other systems only the file's owner can read it.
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
    // Reads the file into m_all, or leaves m_held set when it is there and could not be read.
    void read();
    // Whether the file may be written: one that could not be read is read again first, and never written over.
    bool mayWrite();
    void saveSoon();
    // The planned write: put into words here, written on a worker so the window never waits for the disk.
    void flushAside();
    struct Writer;

    QString m_path;
    QJsonObject m_all;
    // The file is there and could not be read, such as while another program held it. What was changed since is kept
    // here by account and key (null: taken away), and goes on top of the file once it can be read.
    bool m_held = false;
    QJsonObject m_since;
    bool m_dirty = false;
    bool m_planned = false;
    // Gone with the box, so a write planned for later knows not to happen.
    std::shared_ptr<int> m_life = std::make_shared<int>(0);
    // One write at a time, and never an older one over a newer one. Shared with the writes still on their way.
    std::shared_ptr<Writer> m_writer;
    quint64 m_written = 0;
};

}  // namespace PortalAccount
