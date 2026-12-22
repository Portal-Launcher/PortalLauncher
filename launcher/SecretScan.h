// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <optional>

// Looks through what is about to leave the PC in a pack for what should stay: passwords, sign-in tokens and keys. It
// says in which file, of what kind and on which line, and never what it read.
//
// Meant to run on a worker. Only files that hold text are opened, and only up to kTextLimit, so mods, worlds and
// pictures cost nothing.
namespace SecretScan {

constexpr qint64 kTextLimit = 2 * 1024 * 1024;

enum class Kind {
    Environment,      // .env
    PrivateKey,       // a key file, or a key written out as text
    KeyStore,         // .jks, .p12, .kdbx
    Accounts,         // accounts.json, sealed-*.json
    SavedSignIn,      // .git-credentials, .netrc
    Token,            // a sign-in token or an API key, by its looks or by its name
    Webhook,          // the address of a Discord webhook
    Password,         // a setting called password
    AddressPassword,  // a name and password in front of an address
};

struct Found {
    QString path;
    Kind kind = Kind::Token;
    // The first place in the file, from 1. 0 when the whole file is what is meant.
    int line = 0;
    // How many other places the file has.
    int more = 0;
    // A setting of the pack itself, which may not work without the file.
    bool mayBeNeeded = false;

    bool operator==(const Found&) const = default;
};

struct Result {
    QList<Found> found;
    // Text that was too big to look through, or could not be opened.
    QStringList notLookedInto;
    bool cancelled = false;
};

struct File {
    // As it is shown and as it is left out by: relative, with forward slashes.
    QString path;
    QString file;
};

// What a file name alone says.
std::optional<Kind> byName(const QString& path);
// Whether a file of this name holds text a person or a mod writes settings in.
bool isText(const QString& path);
// What the text of a file says.
std::optional<Found> inText(const QString& path, const QByteArray& bytes);
// Whether a value can be a secret at all: eight characters or more, and no number, example, item or file name.
bool looksSecret(const QString& value);

// What was read before, so looking again after a changed choice, and once more when the pack is written, opens only
// the files that changed since.
class Memory {
   public:
    struct Seen {
        qint64 size = -1;
        QDateTime changed;
        std::optional<Found> found;
    };
    std::optional<Seen> of(const QString& file) const;
    void keep(const QString& file, const Seen& seen);

   private:
    mutable QMutex m_lock;
    QHash<QString, Seen> m_seen;
};

Result scan(const QList<File>& files, const std::atomic_bool* cancel = nullptr, Memory* memory = nullptr);

// For scripts and the command line: "password", "webhook", ...
QString id(Kind kind);
// In words for the person: "What looks like a password on line 12 (and 2 more)".
QString why(const Found& found);

}  // namespace SecretScan
