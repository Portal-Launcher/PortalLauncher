// SPDX-License-Identifier: GPL-3.0-only
#include "PastedThing.h"

#include <QDir>
#include <QRegularExpression>
#include <QStringList>
#include <QUrlQuery>

#include "BuildConfig.h"
#include "modplatform/flame/FlameAPI.h"
#include "packsource/GitHubPacks.h"
#include "portalsocial/SocialLink.h"

namespace PlayFlow {

namespace {

Pasted make(Pasted::Kind kind, const QString& id)
{
    Pasted out;
    out.kind = kind;
    out.id = id;
    return out;
}

bool isPackName(const QString& path)
{
    return path.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive) || path.endsWith(QLatin1String(".mrpack"), Qt::CaseInsensitive);
}

QStringList partsOf(const QUrl& url)
{
    return url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
}

// The website's own addresses: modrinth.com/<type>/<slug>[/version/<id>].
Pasted fromModrinthSite(const QUrl& url)
{
    static const QStringList projectTypes = { QStringLiteral("mod"),     QStringLiteral("modpack"),      QStringLiteral("plugin"),
                                              QStringLiteral("shader"),  QStringLiteral("resourcepack"), QStringLiteral("datapack") };
    const QStringList parts = partsOf(url);
    if (parts.size() < 2 || !projectTypes.contains(parts.at(0).toLower()))
        return {};
    const QString type = parts.at(0).toLower();
    const QString slug = parts.at(1);
    static const QRegularExpression slugShape(QStringLiteral("^[0-9A-Za-z][0-9A-Za-z._-]{0,63}$"));
    if (!slugShape.match(slug).hasMatch())
        return {};
    Pasted out;
    if (parts.size() >= 4 && parts.at(2).toLower() == QLatin1String("version") && slugShape.match(parts.at(3)).hasMatch()) {
        out = make(Pasted::Kind::Version, parts.at(3));
        out.project = slug;
    } else {
        out = make(type == QLatin1String("modpack") ? Pasted::Kind::Modpack : Pasted::Kind::Project, slug);
    }
    out.type = type;
    return out;
}

// curseforge.com/minecraft/<section>/<slug>: Discover finds CurseForge projects by number, not
// by name, so this becomes a search.
Pasted fromCurseForgeSite(const QUrl& url)
{
    const QStringList parts = partsOf(url);
    if (parts.size() < 3 || parts.at(0).toLower() != QLatin1String("minecraft"))
        return {};
    const QString section = parts.at(1).toLower();
    QString type;
    if (section == QLatin1String("modpacks"))
        type = QStringLiteral("modpack");
    else if (section == QLatin1String("mc-mods"))
        type = QStringLiteral("mod");
    else if (section == QLatin1String("texture-packs"))
        type = QStringLiteral("resourcepack");
    else if (section == QLatin1String("shaders"))
        type = QStringLiteral("shader");
    else
        return {};
    Pasted out = make(Pasted::Kind::CurseForge, parts.at(2));
    out.type = type;
    return out;
}

// A release is looked through for its pack. A zip that says it is something else, a server or an instance exported from
// another launcher, is only a file to download.
Pasted fromGitHub(const QUrl& url)
{
    const GitHubPacks::Link link = GitHubPacks::readLink(url);
    if (!link.valid() || (isPackName(url.path()) && !GitHubPacks::canBePack(url.fileName())))
        return {};
    Pasted out = make(Pasted::Kind::GitHub, link.repo);
    out.type = QStringLiteral("modpack");
    out.tag = link.tag;
    out.file = link.file;
    return out;
}

Pasted fromSocial(const PortalSocial::Link& link)
{
    using K = PortalSocial::Link::Kind;
    switch (link.kind) {
        case K::Pack: return make(Pasted::Kind::Invite, link.id);
        case K::Friend: return make(Pasted::Kind::Friend, link.id);
        case K::Instance: return make(Pasted::Kind::Instance, link.id);
        case K::Modpack: {
            Pasted out = make(Pasted::Kind::Modpack, link.id);
            out.type = QStringLiteral("modpack");
            return out;
        }
        case K::Mod: return make(Pasted::Kind::Project, link.id);
        case K::Version: return make(Pasted::Kind::Version, link.id);
        case K::None: break;
    }
    return {};
}

}  // namespace

QString Pasted::kindName() const
{
    switch (kind) {
        case Kind::Invite: return QStringLiteral("invite");
        case Kind::Friend: return QStringLiteral("friend");
        case Kind::Instance: return QStringLiteral("instance");
        case Kind::Modpack: return QStringLiteral("modpack");
        case Kind::Project: return QStringLiteral("project");
        case Kind::Version: return QStringLiteral("version");
        case Kind::ShareCode: return QStringLiteral("shareCode");
        case Kind::PackFile: return QStringLiteral("packFile");
        case Kind::PackUrl: return QStringLiteral("packUrl");
        case Kind::CurseForge: return QStringLiteral("curseforge");
        case Kind::GitHub: return QStringLiteral("github");
        case Kind::CurseForgeId: return QStringLiteral("curseforgeId");
        case Kind::None: break;
    }
    return {};
}

QString Pasted::searchWords() const
{
    QString words = id;
    words.replace(QLatin1Char('-'), QLatin1Char(' '));
    words.replace(QLatin1Char('_'), QLatin1Char(' '));
    return words.simplified();
}

bool looksLikeShareCode(const QString& text)
{
    static const QRegularExpression shape(QStringLiteral("\\A[A-Za-z0-9_-]{8,64}\\z"));
    if (!shape.match(text).hasMatch())
        return false;
    // A code is a jumble; a plain word that happens to be eight letters long is somebody typing.
    static const QRegularExpression letter(QStringLiteral("[A-Za-z]"));
    static const QRegularExpression mark(QStringLiteral("[0-9_-]"));
    return letter.match(text).hasMatch() && mark.match(text).hasMatch();
}

QString shareCodeDownload(const QString& code)
{
    return FlameAPI::shareProfileDownloadUrl(code);
}

Pasted readUrl(const QUrl& url)
{
    if (!url.isValid() || url.isEmpty())
        return {};
    if (url.isLocalFile()) {
        const QString path = QDir::toNativeSeparators(url.toLocalFile());
        return isPackName(path) ? make(Pasted::Kind::PackFile, path) : Pasted();
    }
    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("portal") || scheme == QLatin1String("modrinth")) {
        return fromSocial(PortalSocial::parseLink(url));
    }
    // The launcher's own scheme (and Prism's, which every fork answers to) carries two kinds of
    // link from websites: a CurseForge Install button and "import this address". Anything else on
    // it (a sign-in coming back) is not for here.
    const bool own = scheme == QLatin1String("prismlauncher") || scheme == QString(BuildConfig.LAUNCHER_APP_BINARY_NAME).toLower();
    if (scheme == QLatin1String("curseforge") || own) {
        const QUrlQuery query(url);
        const QString host = url.host().toLower();
        if (own && (host == QLatin1String("import") || url.path().startsWith(QLatin1String("/import"), Qt::CaseInsensitive))) {
            const QUrl inner(query.queryItemValue(QStringLiteral("url"), QUrl::FullyDecoded));
            const QString innerScheme = inner.scheme().toLower();
            if (const Pasted github = innerScheme == QLatin1String("https") ? fromGitHub(inner) : Pasted(); github.valid())
                return github;
            return inner.isValid() && (innerScheme == QLatin1String("https") || innerScheme == QLatin1String("http")) ? make(Pasted::Kind::PackUrl, inner.toString())
                                                                                                                      : Pasted();
        }
        if (own && query.queryItemValue(QStringLiteral("platform")).toLower() != QLatin1String("curseforge"))
            return {};
        static const QRegularExpression number(QStringLiteral("^[0-9]{1,12}$"));
        const QString addon = query.queryItemValue(QStringLiteral("addonId"));
        if (!number.match(addon).hasMatch())
            return {};
        Pasted out = make(Pasted::Kind::CurseForgeId, addon);
        const QString file = query.queryItemValue(QStringLiteral("fileId"));
        if (number.match(file).hasMatch())
            out.file = file;
        return out;
    }
    if (scheme != QLatin1String("https") && scheme != QLatin1String("http"))
        return {};
    if (const PortalSocial::Link share = PortalSocial::parseLink(url); share.valid())
        return fromSocial(share);
    const QString host = url.host().toLower();
    if (host == QLatin1String("modrinth.com") || host == QLatin1String("www.modrinth.com")) {
        if (Pasted site = fromModrinthSite(url); site.valid())
            return site;
    }
    if (host == QLatin1String("curseforge.com") || host == QLatin1String("www.curseforge.com")) {
        if (Pasted site = fromCurseForgeSite(url); site.valid())
            return site;
    }
    if (Pasted github = fromGitHub(url); github.valid())
        return github;
    // Any other address is only worth offering when it names a pack.
    if (isPackName(url.path()))
        return make(Pasted::Kind::PackUrl, url.toString());
    // CurseForge's own download address for a share code.
    if (host == QLatin1String("api.curseforge.com") && url.path().contains(QLatin1String("/shared-profile/")))
        return make(Pasted::Kind::PackUrl, url.toString());
    return {};
}

Pasted readPasted(const QString& text)
{
    QString typed = text.trimmed();
    // Quotes from a chat app or a protocol handler, and a stray line break after a link.
    if (typed.size() >= 2 && typed.startsWith(QLatin1Char('"')) && typed.endsWith(QLatin1Char('"')))
        typed = typed.mid(1, typed.size() - 2).trimmed();
    if (typed.isEmpty() || typed.contains(QLatin1Char('\n')))
        return {};

    if (looksLikeShareCode(typed)) {
        Pasted out = make(Pasted::Kind::ShareCode, typed);
        // Invite ids are letters and digits only.
        static const QRegularExpression inviteShape(QStringLiteral("^[0-9A-Za-z]{1,64}$"));
        if (inviteShape.match(typed).hasMatch())
            out.inviteToo = typed;
        return out;
    }

    // A path on this PC, written with either slash, or a file:// address.
#ifdef Q_OS_WIN
    static const QRegularExpression drive(QStringLiteral("^[A-Za-z]:[\\\\/]"));
    if (drive.match(typed).hasMatch() || typed.startsWith(QLatin1String("\\\\")) || typed.startsWith(QLatin1Char('/')))
        return isPackName(typed) ? make(Pasted::Kind::PackFile, QDir::toNativeSeparators(typed)) : Pasted();
#else
    // Here a path starts at "/", or at the home folder as a terminal writes it.
    if (typed.startsWith(QLatin1String("~/")))
        typed = QDir::home().filePath(typed.mid(2));
    if (typed.startsWith(QLatin1Char('/')))
        return isPackName(typed) ? make(Pasted::Kind::PackFile, QDir::cleanPath(typed)) : Pasted();
#endif

    // People and chat apps drop the scheme off a site address.
    static const QRegularExpression bareSite(QStringLiteral("^(www\\.)?(modrinth\\.com|curseforge\\.com|github\\.com)/"), QRegularExpression::CaseInsensitiveOption);
    if (!typed.contains(QStringLiteral("://")) && bareSite.match(typed).hasMatch())
        typed.prepend(QStringLiteral("https://"));
    if (!typed.contains(QLatin1Char(':')))
        return {};
    return readUrl(QUrl(typed, QUrl::TolerantMode));
}

}  // namespace PlayFlow
