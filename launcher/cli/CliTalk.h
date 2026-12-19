// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <functional>

#include "CliCommand.h"

class QLocalSocket;

// How a launcher that was asked something from a terminal gets its answer from the one that is
// already running. The single-instance channel only says "received", so the one that asks opens
// a small server of its own, sends its name along, and the running launcher calls back on it.
namespace Cli {

// "portal-cli-" and 32 hex digits. Nothing else is ever called back.
QString newReplyName();
bool isReplyName(const QString& name);

// Listens under a fresh name, has `send` deliver the question with that name in it, and waits
// for the answer: for as long as the running launcher keeps the line open, since an export can
// take minutes. A launcher that is still starting is asked again for `patienceMs`.
// Blocks; for a process that has nothing else to do.
Answer ask(const std::function<bool(const QString& replyName)>& send, int patienceMs = 20000);

// The line back, on the side that answers. Opening it tells the other side its question arrived;
// closing it without an answer (the launcher quit) tells it there will be none.
class Reply : public QObject {
    Q_OBJECT
   public:
    Reply(const QString& name, QObject* parent);
    ~Reply() override;

    void send(const Answer& answer);
    // One call for an answer that is ready at once.
    static void send(const QString& name, const Answer& answer, QObject* parent);

   private:
    QLocalSocket* m_socket = nullptr;
};

}  // namespace Cli
