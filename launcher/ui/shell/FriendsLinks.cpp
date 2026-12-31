// SPDX-License-Identifier: GPL-3.0-only
#include "FriendsLinks.h"

#include <QRegularExpression>

#include <algorithm>

#include "BuildConfig.h"
#include "FriendsBackend.h"
#include "PlayWayIn.h"
#include "ShellWindow.h"
#include "modplatform/modrinth/shared/ModrinthSharedApi.h"
#include "modplatform/modrinth/shared/ModrinthSignInTask.h"
#include "playflow/PastedThing.h"
#include "portalsocial/SocialLink.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal::FriendsLinks {

void deliver(QList<QUrl>& urls)
{
    // A sign-in coming back from Modrinth's page, also when there is no window yet to show it in
    bool signIn = false;
    bool tooLate = false;
    urls.removeIf([&](const QUrl& url) {
        const auto outcome = ModrinthSignInTask::takeLink(url);
        signIn = signIn || outcome != ModrinthSignInTask::LinkOutcome::NotOne;
        tooLate = tooLate || outcome == ModrinthSignInTask::LinkOutcome::TooLate;
        return outcome != ModrinthSignInTask::LinkOutcome::NotOne;
    });
    Window* window = Window::active();
    Friends* friends = Friends::forWindow(window);
    if (!friends)
        return;

    using PortalSocial::Link;
    QList<QUrl> rest;
    bool took = signIn;
    if (tooLate && !ModrinthShared::isSignedIn())
        friends->sayModrinthTooLate();
    WayIn* way = WayIn::current();
    for (const QUrl& url : std::as_const(urls)) {
        const Link link = PortalSocial::parseLink(url);
        if (link.valid() && link.isPortal()) {
            took = true;
            friends->deliverLink(PortalSocial::kindName(link.kind), link.id);
            continue;
        }
        // Everything else the new window opens itself: packs and their links, Modrinth's and
        // CurseForge's, and a word for what it cannot use. Only a sign-in coming back on the
        // launcher's own scheme goes on to the older code, which opens nothing for it.
        const QString scheme = url.scheme().toLower();
        const bool signInReply = !PlayFlow::readUrl(url).valid() &&
                                 (scheme == QLatin1String("prismlauncher") || scheme == QString(BuildConfig.LAUNCHER_APP_BINARY_NAME).toLower());
        // The classic window brings packs and files in by its own dialogs; pages of mods it has none for.
        using Kind = PlayFlow::Pasted::Kind;
        const Kind kind = PlayFlow::readUrl(url).kind;
        const bool forClassic = window->behindClassic() && kind != Kind::Project && kind != Kind::Version && kind != Kind::CurseForge;
        if (!way || signInReply || forClassic) {
            rest.append(url);
            continue;
        }
        took = true;
        way->open(url);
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
        static const QRegularExpression site(QStringLiteral("^(www\\.)?(modrinth|portallauncher)\\.com/"),
                                             QRegularExpression::CaseInsensitiveOption);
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

bool alreadyFriends(const QVariantList& friends, const QString& name)
{
    return std::any_of(friends.begin(), friends.end(), [&](const QVariant& one) {
        const QVariantMap person = one.toMap();
        return person.value(QStringLiteral("name")).toString().compare(name, Qt::CaseInsensitive) == 0 && person.value(QStringLiteral("confirmed"), true).toBool();
    });
}

}  // namespace Portal::FriendsLinks
