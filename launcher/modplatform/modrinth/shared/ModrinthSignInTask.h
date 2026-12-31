// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher fork - Modrinth Shared Instances support
 *
 *  Signs in to a Modrinth account with the same browser flow the official
 *  Modrinth App uses: open modrinth.com/auth/sign-in with a key made for this
 *  one sign-in, and wait for the session it locks with that key. It comes to a
 *  port on this PC, or as a modrinth://auth link when the browser keeps the
 *  page away from the port.
 */
#pragma once

#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>

#include <memory>

#include "ModrinthSignInSeal.h"
#include "playflow/ProtocolKey.h"
#include "tasks/Task.h"

class ModrinthSignInTask : public Task {
    Q_OBJECT
   public:
    explicit ModrinthSignInTask(QObject* parent = nullptr);
    ~ModrinthSignInTask() override;

    enum class LinkOutcome {
        NotOne,   // some other link
        Taken,    // the answer to a sign-in that is waiting, or that is through already
        TooLate,  // nothing waits for it any more
    };
    // Gives a modrinth://auth link to the sign-in it answers.
    static LinkOutcome takeLink(const QUrl& url);

    bool copyLink() const;
    bool abort() override;

   protected:
    void executeTask() override;

   private slots:
    void onNewConnection();

   private:
    void borrowLinks();
    void stopWaiting();
    void handleCode(const QString& answer, QTcpSocket* socket);
    void check(const QString& code, QTcpSocket* socket, int again);
    void reply(QTcpSocket* socket, const QByteArray& answer);

    ModrinthSignInSeal m_seal;
    std::unique_ptr<PlayFlow::ProtocolKey::Loan> m_links;
    QString m_link;
    QTcpServer* m_server = nullptr;
    bool m_done = false;
    bool m_aborted = false;
    bool m_checking = false;
    int m_open = 0;
    int m_tried = 0;
};
