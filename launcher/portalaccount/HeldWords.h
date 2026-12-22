// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QVariantList>

namespace PortalAccount {

// What Portal's service holds about an account, in words: [{ kind, what }], one entry for each kind of thing, with
// "Nothing" where there is none. From what the service itself answers to GET /me, /friends, /me/sessions, /sync and
// /stats. The website's account page says the same (portal-web, src/js/account.js, "what Portal has").
QVariantList heldWords(const QJsonObject& me, const QJsonObject& friends, const QJsonObject& sessions, const QJsonObject& sync, const QJsonObject& stats);

}  // namespace PortalAccount
