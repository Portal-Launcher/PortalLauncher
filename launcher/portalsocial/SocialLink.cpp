// SPDX-License-Identifier: GPL-3.0-only
#include "SocialLink.h"

#include <QRegularExpression>
#include <QStringList>

namespace PortalSocial {

namespace {

bool validPackId(const QString& id)
{
    static const QRegularExpression pattern(QStringLiteral("^[0-9A-Za-z]{1,64}$"));
    return pattern.match(id).hasMatch();
}

bool validSlug(const QString& slug)
{
    static const QRegularExpression pattern(QStringLiteral("^[0-9A-Za-z][0-9A-Za-z._-]{0,63}$"));
    return pattern.match(slug).hasMatch();
}

// Instance ids are folder names, so anything a folder name can be, minus what could climb out of the instances folder.
bool validInstanceId(const QString& id)
{
    if (id.isEmpty() || id.size() > 255 || id == QLatin1String(".") || id == QLatin1String(".."))
        return false;
    for (const QChar c : id) {
        if (c.unicode() < 0x20 || QStringLiteral("<>:\"/\\|?*").contains(c))
            return false;
    }
    return true;
}

// The path split into decoded segments, or nothing when a segment would not survive being a single folder or name.
bool segmentsOf(const QUrl& url, QStringList& out)
{
    out.clear();
    for (const QString& raw : url.path(QUrl::FullyEncoded).split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        const QString decoded = QUrl::fromPercentEncoding(raw.toUtf8());
        if (decoded.contains(QLatin1Char('/')) || decoded.contains(QLatin1Char('\\')))
            return false;
        out.append(decoded);
    }
    return true;
}

Link make(Link::Kind kind, const QString& id)
{
    Link link;
    link.kind = kind;
    link.id = id;
    return link;
}

Link fromPortal(const QUrl& url)
{
    QStringList parts;
    if (!segmentsOf(url, parts))
        return {};
    // portal://pack/abc has the kind as the host; portal:///pack/abc and portal:pack/abc have it first in the path.
    QString kind = url.host().toLower();
    if (kind.isEmpty()) {
        if (parts.isEmpty())
            return {};
        kind = parts.takeFirst().toLower();
    }
    if (parts.size() != 1)
        return {};
    const QString id = parts.first();
    if (kind == QLatin1String("pack"))
        return validPackId(id) ? make(Link::Kind::Pack, id) : Link();
    if (kind == QLatin1String("friend"))
        return validUsername(id) ? make(Link::Kind::Friend, id) : Link();
    if (kind == QLatin1String("instance"))
        return validInstanceId(id) ? make(Link::Kind::Instance, id) : Link();
    return {};
}

Link fromModrinthApp(const QUrl& url)
{
    QStringList parts;
    if (!segmentsOf(url, parts))
        return {};
    QString kind = url.host().toLower();
    if (kind.isEmpty()) {
        if (parts.isEmpty())
            return {};
        kind = parts.takeFirst().toLower();
    }
    if (parts.size() != 1 || !validSlug(parts.first()))
        return {};
    if (kind == QLatin1String("modpack"))
        return make(Link::Kind::Modpack, parts.first());
    if (kind == QLatin1String("mod"))
        return make(Link::Kind::Mod, parts.first());
    if (kind == QLatin1String("version"))
        return make(Link::Kind::Version, parts.first());
    return {};
}

Link fromWebShare(const QUrl& url)
{
    const QString host = url.host().toLower();
    const bool portal = isPortalSite(host);
    if (!portal && host != QLatin1String("modrinth.com") && !host.endsWith(QLatin1String(".modrinth.com")))
        return {};
    QStringList parts;
    if (!segmentsOf(url, parts))
        return {};
    // Portal's own address has the invite right after /join, and nowhere else.
    if (portal) {
        if (parts.size() != 2 || parts.first() != QLatin1String("join") || !validPackId(parts.at(1)))
            return {};
        Link link = make(Link::Kind::Pack, parts.at(1));
        link.fromWeb = true;
        return link;
    }
    const qsizetype at = parts.indexOf(QStringLiteral("share"));
    if (at < 0 || at + 1 >= parts.size() || !validPackId(parts.at(at + 1)))
        return {};
    Link link = make(Link::Kind::Pack, parts.at(at + 1));
    link.fromWeb = true;
    return link;
}

}  // namespace

bool validUsername(const QString& name)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_-]{1,39}$"));
    return pattern.match(name).hasMatch();
}

Link parseLink(const QUrl& url)
{
    if (!url.isValid())
        return {};
    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("portal"))
        return fromPortal(url);
    if (scheme == QLatin1String("modrinth"))
        return fromModrinthApp(url);
    if (scheme == QLatin1String("https") || scheme == QLatin1String("http"))
        return fromWebShare(url);
    return {};
}

Link parseLink(const QString& text)
{
    QString trimmed = text.trimmed();
    // A protocol handler can hand the address over inside quotes.
    if (trimmed.size() >= 2 && trimmed.startsWith(QLatin1Char('"')) && trimmed.endsWith(QLatin1Char('"')))
        trimmed = trimmed.mid(1, trimmed.size() - 2).trimmed();
    if (trimmed.isEmpty())
        return {};
    return parseLink(QUrl(trimmed, QUrl::TolerantMode));
}

QString packLink(const QString& id)
{
    return QStringLiteral("portal://pack/") + QString::fromUtf8(QUrl::toPercentEncoding(id));
}

QString inviteWebLink(const QString& id)
{
    return QStringLiteral("https://modrinth.com/share/") + QString::fromUtf8(QUrl::toPercentEncoding(id));
}

QString joinLink(const QString& id)
{
    return QStringLiteral("https://portallauncher.com/join/") + QString::fromUtf8(QUrl::toPercentEncoding(id));
}

bool isPortalSite(const QString& host)
{
    const QString h = host.toLower();
    return h == QLatin1String("portallauncher.com") || h == QLatin1String("www.portallauncher.com");
}

QString friendLink(const QString& username)
{
    return QStringLiteral("portal://friend/") + QString::fromUtf8(QUrl::toPercentEncoding(username));
}

QString instanceLink(const QString& instanceId)
{
    return QStringLiteral("portal://instance/") + QString::fromUtf8(QUrl::toPercentEncoding(instanceId));
}

QString kindName(Link::Kind kind)
{
    switch (kind) {
        case Link::Kind::Pack: return QStringLiteral("pack");
        case Link::Kind::Friend: return QStringLiteral("friend");
        case Link::Kind::Instance: return QStringLiteral("instance");
        case Link::Kind::Modpack: return QStringLiteral("modpack");
        case Link::Kind::Mod: return QStringLiteral("mod");
        case Link::Kind::Version: return QStringLiteral("version");
        case Link::Kind::None: break;
    }
    return {};
}

}  // namespace PortalSocial
