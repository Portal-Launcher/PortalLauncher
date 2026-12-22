// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>

// What comes in on the port that waits for Modrinth's sign-in page. Every page open in the browser can ask it something
// too, so what is not the browser going there itself with a session is left alone and costs the sign-in nothing.
namespace ModrinthSignIn {

struct Asked {
    enum class Kind {
        Unfinished,  // the rest of it has not arrived
        TooLong,     // more than a browser sends
        Other,       // a picture for the tab, another page's script
        Session,     // the sign-in page handing over its session
    };
    Kind kind = Kind::Unfinished;
    QString code;
};

// Reads what has arrived of one request.
Asked read(const QByteArray& arrived);

enum class Page { SignedIn, NotSignedIn, Nothing };
QByteArray answer(Page page, const QString& name = QString());

}  // namespace ModrinthSignIn
