// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "portalsocial/SocialApi.h"

namespace PortalAccount {

class People;

// The friends of the Portal account, in the shapes the friends page already reads, so the page does
// not care where they come from. Friends, requests and names are Portal's; everything about shared
// packs still goes to Modrinth, through the api it was made with.
PortalSocial::SocialApi* peopleApi();
PortalSocial::PresenceFeed* peoplePresence(QObject* parent);

// The friend list as Modrinth would word it: "id" is who a request went to, "friend_id" who sent it.
QJsonDocument friendListJson(const People& people, const QString& me);

}  // namespace PortalAccount
