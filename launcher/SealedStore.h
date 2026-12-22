// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

// Windows seals bytes for the Windows user (DPAPI, without a question): nobody else, and no other PC, can open them.
namespace Sealing {

// Only on Windows. On the other systems seal() and open() give back what they got.
bool works();
// Nothing when Windows refuses.
std::optional<QByteArray> seal(const QByteArray& plain);
std::optional<QByteArray> open(const QByteArray& sealed);

}  // namespace Sealing

// Sign-ins and keys, each sealed, in a file of their own beside accounts.json. The file is named after the PC and its
// user, so a folder that is used on two PCs keeps a set for each. A sign-in that is lost cannot be got back, so:
//  - an entry that cannot be opened stays in the file as it is until something else is kept under its name,
//  - what could not be sealed, written and read back is said to be so, and its owner keeps it where it was.
class SealedStore {
   public:
    using Turn = std::function<std::optional<QByteArray>(const QByteArray&)>;
    struct Sealer {
        // Empty: nothing new is sealed here (a portable copy), but what was sealed before still opens.
        Turn seal;
        Turn open;
    };

    enum class State { None, Open, Closed };
    struct Entry {
        State state = State::None;
        QByteArray value;
        // The value that was still in the plain file when this one took its place, as a hash.
        QByteArray over;

        // Whether this is the newer of the two when the plain file has `plain`. An older Portal that was used since
        // has written something else there, and that counts then.
        bool replaced(const QByteArray& plain) const;
    };

    struct Item {
        QString name;
        QByteArray value;
        // What the plain file still has for it, if anything.
        QByteArray replaces = {};
        // Instead of a value: an entry that could not be opened, put back if the file has none of that name.
        QByteArray sealed = {};
    };

    SealedStore(const QString& path, Sealer sealer);
    ~SealedStore();
    SealedStore(const SealedStore&) = delete;
    SealedStore& operator=(const SealedStore&) = delete;

    // "sealed-<PC and user, hashed>.json", or empty when this system does not seal or does not say who is asking.
    static QString fileName();

    bool seals() const { return static_cast<bool>(m_sealer.seal); }

    // Opened once and remembered.
    Entry find(const QString& name);
    // What did not open, or could not be read, is looked at once more: Windows or a virus scanner may have been busy.
    void tryAgain();
    // An entry as it is in the file, for putting it back later.
    QByteArray sealedBytes(const QString& name);

    // Keeps these, and says which of them are in the file for certain: written, read back and compared.
    QSet<QString> keep(const QList<Item>& items);
    // False when it could not be written; it is tried again with the next change.
    bool forget(const QStringList& names);

   private:
    enum class Seen { Fine, Busy, Broken };
    // Reads the file into m_file. What was known stays when it cannot be read.
    Seen read();
    bool write(const QHash<QString, QByteArray>& add);
    Entry opened(const QString& name);
    std::optional<QByteArray> sealed(const Item& item) const;
    bool stands(const Item& item);

    struct Known {
        QByteArray text;
        Entry entry;
    };

    QMutex m_lock;
    QString m_path;
    Sealer m_sealer;
    // Name to sealed bytes in base64, as the file had it last.
    QHash<QString, QByteArray> m_file;
    QHash<QString, Known> m_known;
    // The values this Portal works with, for telling its own changes from those of another copy.
    QHash<QString, QByteArray> m_mine;
    QSet<QString> m_forget;
    // The file is gone or damaged, and is written anew from what is known.
    bool m_lost = false;
    QByteArray m_setAside;
};
