// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>

// The portal:// link handler, written for the current user only (nothing that needs an
// administrator). The installer writes the same keys; a copied build or a zip never ran it,
// so the launcher puts them in itself on start when they are missing or point at another copy.
//
// `classes` is the key under HKEY_CURRENT_USER that holds the link handlers: normally
// "Software\Classes". Tests give a scratch key of their own instead.
namespace PlayFlow::ProtocolKey {

enum class State {
    Missing,    // no handler for the scheme
    Ours,       // opens this very program
    Elsewhere,  // opens another program, or another copy of this one
};

// What Windows is told to run: the program in quotes, then the link.
QString commandFor(const QString& program);

State state(const QString& classes, const QString& scheme, const QString& program);

// Writes the handler (a name, "URL Protocol", an icon and the open command). False with a
// reason when the registry said no.
bool write(const QString& classes, const QString& scheme, const QString& label, const QString& program, QString* error = nullptr);

// Writes it only when it is missing or opens something else. True when it wrote.
bool ensure(const QString& classes, const QString& scheme, const QString& label, const QString& program, QString* error = nullptr);

// Has a scheme open this program for as long as it lives, and then gives it back to the program it opened before. A
// scheme that opened nothing stays with this one.
class Loan {
   public:
    Loan(const QString& classes, const QString& scheme, const QString& label, const QString& program);
    ~Loan();
    Loan(const Loan&) = delete;
    Loan& operator=(const Loan&) = delete;

   private:
    QString m_root;
    QString m_program;
    // The command to put back. Null when there is nothing to put back.
    QString m_before;
#ifdef Q_OS_WIN
    // The one in front of it is for everybody on this PC: taking this user's away shows it again.
    bool m_hides = false;
#endif
};

// Takes a scratch key away again. For tests: it refuses anything under Software\Classes.
bool removeScratch(const QString& key);

}  // namespace PlayFlow::ProtocolKey
