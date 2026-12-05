// SPDX-License-Identifier: GPL-3.0-only
#include "FriendsLinks.h"

#include <QRegularExpression>

#include "FriendsBackend.h"
#include "ShellWindow.h"
#include "portalsocial/SocialLink.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal::FriendsLinks {

void deliver(QList<QUrl>& urls)
{
    Window* window = Window::active();
    Friends* friends = Friends::forWindow(window);
    if (!friends)
        return;

    using PortalSocial::Link;
    QList<QUrl> rest;
    bool took = false;
    for (const QUrl& url : std::as_const(urls)) {
        const Link link = PortalSocial::parseLink(url);
        // A modpack link is an install, which the older import code still does.
        if (!link.valid() || link.kind == Link::Kind::Modpack) {
            rest.append(url);
            continue;
        }
        took = true;
        friends->deliverLink(PortalSocial::kindName(link.kind), link.id);
    }
    urls = rest;
    if (!took)
        return;
#ifdef LAUNCHER_UI_DRIVER
    // A scripted run stays where nobody sees it.
    if (UiDriver::requested())
        return;
#endif
    window->raise();
}

QString inviteIdFromText(const QString& text)
{
    QString typed = text.trimmed();
    if (typed.size() >= 2 && typed.startsWith(QLatin1Char('"')) && typed.endsWith(QLatin1Char('"')))
        typed = typed.mid(1, typed.size() - 2).trimmed();
    if (typed.isEmpty())
        return {};
    static const QRegularExpression bare(QStringLiteral("^[0-9A-Za-z]{1,64}$"));
    if (bare.match(typed).hasMatch())
        return typed;
    // Chat apps and people both drop the scheme off a link.
    if (!typed.contains(QStringLiteral("://"))) {
        static const QRegularExpression site(QStringLiteral("^(www\\.)?modrinth\\.com/"), QRegularExpression::CaseInsensitiveOption);
        if (!site.match(typed).hasMatch())
            return {};
        typed.prepend(QStringLiteral("https://"));
    }
    const PortalSocial::Link link = PortalSocial::parseLink(typed);
    return link.kind == PortalSocial::Link::Kind::Pack ? link.id : QString();
}

QString inviteOutcome(bool ok, int status, const QString& packId, bool alreadyHave)
{
    if (ok && !packId.isEmpty())
        return alreadyHave ? QStringLiteral("already") : QStringLiteral("found");
    // An answer without a pack, or a plain no, means the link itself is done for.
    if (ok || status == 404 || status == 410 || status == 400)
        return QStringLiteral("gone");
    return QStringLiteral("offline");
}

QString requestOutcome(bool ok, int status)
{
    if (ok)
        return QStringLiteral("sent");
    if (status == 404)
        return QStringLiteral("notFound");
    if (status == 429)
        return QStringLiteral("limited");
    return QStringLiteral("offline");
}

}  // namespace Portal::FriendsLinks
