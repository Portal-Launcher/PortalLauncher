// SPDX-License-Identifier: GPL-3.0-only
#include "FriendsLinks.h"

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

}  // namespace Portal::FriendsLinks
