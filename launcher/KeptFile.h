// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QDeadlineTimer>
#include <QFileDevice>
#include <QString>
#include <functional>
#include <optional>

// One of Portal's own small files: the accounts, the groups, the notes on an instance.
//
// A file that is not there and a file that cannot be read right now (another program has it open, the drive hiccuped) look
// the same to a store that only asks "what did you read?": empty. The store then saves its emptiness over a good file. This
// class keeps the two apart, and the store that owns it cannot save before it has seen what is there.
//
// It belongs to the store and lives on the store's thread. A worker that only writes uses the static save().
class KeptFile {
   public:
    enum class State {
        NotRead,
        Missing,
        Read,
        Unreadable,  // there, but not to be read
    };

    KeptFile() = default;
    // `lost` tells the player what is not there when the file turns out damaged: "It could not be read, so ...". Empty for a
    // store that tells by itself, see keptAs().
    explicit KeptFile(QString path, QString lost = {});

    const QString& path() const { return m_path; }
    State state() const { return m_state; }

    // All of it, or nothing when it is missing or cannot be read. Waits a quarter of a second at most for whoever has it.
    std::optional<QByteArray> read();

    // What was read makes no sense. It is moved aside; until that worked nothing is written over it.
    void damaged();
    // Where the damaged one went, empty when there was none.
    const QString& keptAs() const { return m_keptAs; }

    // Whether a store may write or remove now. When the file could not be read before, or has appeared since, it is read
    // first and handed to `merge`, which puts what it says under what the store holds and answers whether it made sense.
    // False: still not to be read, so keep the change and ask again later. Never waits. A file that has refused for half a
    // minute is renamed aside, so what is in it stays and the store can go on.
    bool ready(const std::function<bool(const QByteArray&)>& merge);
    // The same for a store that has nothing to save and only wants to know: never renames.
    bool tryAgain(const std::function<bool(const QByteArray&)>& merge);

    // Both only after ready(). Empty when it worked, else why not. The first time it waits a moment for whoever has the file;
    // a store that asks again after that is answered at once, and the player hears of it when it goes on for half a minute.
    QString write(const QByteArray& data, QFileDevice::Permissions permissions = {});
    QString remove();
    // For a store whose worker does the writing: the file is there from now on, and it is ours.
    void written() { m_state = State::Read; }

    // Goes through the copies that were set aside of this file ("<name>.bad" and the dated ones), for somebody who signs out:
    // nothing of them stays behind in one. `without` gives back what a copy may keep, or nothing when it has to go whole,
    // as one does that cannot be read. Any thread.
    static void cleanCopies(const QString& path, const std::function<std::optional<QByteArray>(const QByteArray&)>& without);

    // Replaces the file in one step and tries again for a quarter of a second when somebody has it open. Any thread.
    static QString save(const QString& path, const QByteArray& data, QFileDevice::Permissions permissions = {}, int tries = 5);
    // Reads all of it or says that it could not. Any thread.
    static std::optional<QByteArray> bytesOf(const QString& path, State* state, int tries = 5);

   private:
    QString m_path;
    QString m_lost;
    QString m_keptAs;
    State m_state = State::NotRead;
    QDeadlineTimer m_patience;
    // Since when writing has been refused.
    std::optional<QDeadlineTimer> m_refused;
};
