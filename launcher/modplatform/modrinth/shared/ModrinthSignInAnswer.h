// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

// What comes in on the port that waits for Modrinth's sign-in page. Every page open in the browser can ask it something
// too, so what does not come from that page is left alone and costs the sign-in nothing.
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

// Reads what has arrived of one request. The sign-in page hands its answer over in a hidden frame, or in a request its
// button makes, with the number (nonce) it was opened with. No other page knows that one, so it settles who is asking.
// Without a number only the browser going there, in the tab or in a frame, counts.
Asked read(const QByteArray& arrived, const QString& nonce = QString());

// The same answer as a link, modrinth://auth?code=...&nonce=..., for a browser that keeps pages away from this PC.
struct LinkAnswer {
    bool is = false;
    QString code;
    QString nonce;
};
LinkAnswer readLink(const QUrl& url);

enum class Page { SignedIn, NotSignedIn, Nothing };
QByteArray answer(Page page, const QString& name = QString());

}  // namespace ModrinthSignIn
