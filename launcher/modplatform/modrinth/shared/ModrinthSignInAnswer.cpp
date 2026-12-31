// SPDX-License-Identifier: GPL-3.0-only
#include "ModrinthSignInAnswer.h"

#include <QCoreApplication>
#include <QHash>
#include <QUrlQuery>

#include "BuildConfig.h"

namespace ModrinthSignIn {

namespace {
constexpr qsizetype kMost = 32 * 1024;
}

Asked read(const QByteArray& arrived, const QString& nonce)
{
    // Its headers say who asks, so nothing is decided before they are all here
    const qsizetype end = arrived.indexOf("\r\n\r\n");
    if (end < 0)
        return { arrived.size() > kMost ? Asked::Kind::TooLong : Asked::Kind::Unfinished, {} };

    const QList<QByteArray> lines = arrived.left(end).split('\n');
    QHash<QByteArray, QByteArray> headers;
    for (qsizetype i = 1; i < lines.size(); i++) {
        const qsizetype colon = lines.at(i).indexOf(':');
        if (colon > 0)
            headers.insert(lines.at(i).left(colon).trimmed().toLower(), lines.at(i).mid(colon + 1).trimmed().toLower());
    }
    const Asked other{ Asked::Kind::Other, {} };
    // e.g. "GET /?code=mra_... HTTP/1.1"
    const QList<QByteArray> parts = lines.first().trimmed().split(' ');
    if (parts.size() < 2 || parts.at(0) != "GET" || !parts.at(1).startsWith('/'))
        return other;
    const QUrlQuery query(QUrl(QStringLiteral("http://localhost") + QString::fromUtf8(parts.at(1))));
    const QString code = query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
    if (code.isEmpty())
        return other;
    if (!nonce.isEmpty())
        return query.queryItemValue(QStringLiteral("nonce"), QUrl::FullyDecoded) == nonce ? Asked{ Asked::Kind::Session, code } : other;
    // The browser says when it goes to a page, and when a page asked for something. Not every browser says it.
    if (headers.contains("sec-fetch-mode") && headers.value("sec-fetch-mode") != "navigate")
        return other;
    if (headers.contains("sec-fetch-dest") && headers.value("sec-fetch-dest") != "document" && headers.value("sec-fetch-dest") != "iframe")
        return other;
    // A script asking another address names the page it is on
    if (headers.contains("origin") && !headers.contains("sec-fetch-mode"))
        return other;
    return { Asked::Kind::Session, code };
}

LinkAnswer readLink(const QUrl& url)
{
    if (url.scheme().toLower() != QLatin1String("modrinth") || url.host().toLower() != QLatin1String("auth"))
        return {};
    const QUrlQuery query(url);
    return { true, query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded), query.queryItemValue(QStringLiteral("nonce"), QUrl::FullyDecoded) };
}

QByteArray answer(Page page, const QString& name)
{
    if (page == Page::Nothing)
        return "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    const bool in = page == Page::SignedIn;
    const auto tr = [](const char* text) { return QCoreApplication::translate("ModrinthSignIn", text); };
    const QString title = in ? tr("Signed in") : tr("Not signed in");
    const QString words = in ? tr("%1 is now connected to the Modrinth account %2.<br>You can close this tab.").arg(BuildConfig.LAUNCHER_DISPLAYNAME, name.toHtmlEscaped())
                             : tr("Modrinth did not accept this sign-in. Go back to %1 and sign in again.").arg(BuildConfig.LAUNCHER_DISPLAYNAME);
    const QByteArray body = QStringLiteral(
                                "<!doctype html><meta charset=\"utf-8\"><title>%1</title>"
                                "<body style=\"font-family:system-ui;background:#16181c;color:#ecf9fb;display:grid;"
                                "place-items:center;height:100vh;margin:0\">"
                                "<div style=\"text-align:center\"><h1 style=\"color:%2\">%1%3</h1><p>%4</p></div>")
                                .arg(title, in ? QStringLiteral("#1bd96a") : QStringLiteral("#ecf9fb"), in ? QStringLiteral(" &#10004;") : QString(), words)
                                .toUtf8();
    return "HTTP/1.1 200 OK\r\nContent-Type: text/html;charset=utf-8\r\nContent-Length: " + QByteArray::number(body.size()) +
           "\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n" + body;
}

}  // namespace ModrinthSignIn
