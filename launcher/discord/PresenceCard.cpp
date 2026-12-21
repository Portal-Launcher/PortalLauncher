// SPDX-License-Identifier: GPL-3.0-only
#include "PresenceCard.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QPair>
#include <QRegularExpression>
#include <QStringList>
#include <QTextBoundaryFinder>
#include <QUrl>
#include <utility>

namespace PortalDiscord {

namespace {

QString joined(const QStringList& parts)
{
    QStringList said;
    for (const QString& part : parts) {
        if (!part.isEmpty())
            said.append(part);
    }
    return said.join(QStringLiteral(" \u00B7 "));
}

// True when a name already says something, so the second line need not say it again. "1.21" is not in "1.21.4".
bool says(const QString& name, const QString& what)
{
    if (what.isEmpty())
        return false;
    const QRegularExpression word(QStringLiteral("(?<![\\w.])v?") + QRegularExpression::escape(what) + QStringLiteral("(?![\\w]|\\.\\d)"),
                                  QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    return word.match(name).hasMatch();
}

// A line as Discord takes it: at least two characters, or it refuses the whole card.
QString line(const QString& text)
{
    const QString clipped = clipText(text);
    if (clipped.isEmpty() || clipped.toUcs4().size() > 1)
        return clipped;
    return QStringLiteral("\u201C") + clipped + QStringLiteral("\u201D");
}

QString buttonLabelFor(const QString& page)
{
    const QString host = QUrl(page).host();
    if (host == QLatin1String("modrinth.com") || host.endsWith(QLatin1String(".modrinth.com")))
        return QCoreApplication::translate("PortalDiscord", "View on Modrinth");
    if (host == QLatin1String("curseforge.com") || host.endsWith(QLatin1String(".curseforge.com")))
        return QCoreApplication::translate("PortalDiscord", "View on CurseForge");
    return QCoreApplication::translate("PortalDiscord", "See the modpack");
}

// Offered on every card Portal fills, with or without a game, but never on one cut down to "Minecraft" alone: that
// choice asks the card to say as little as it can.
void offerPortal(Card& card, const Choices& choices)
{
    if (!choices.getPortal)
        return;
    card.getUrl = QString::fromLatin1(kGetPortalUrl);
    card.getLabel = clipText(QCoreApplication::translate("PortalDiscord", "Get Portal Launcher"), kMaxButtonLabel);
}

Card gameCard(const Choices& choices, const Game& game, int others)
{
    Card card;
    // The game is named wherever the pack's name is not: the card's own header says Portal Launcher.
    const QString minecraft = QStringLiteral("Minecraft");
    const QString more = others > 0 ? QCoreApplication::translate("PortalDiscord", "and %1 more").arg(others) : QString();
    const bool named = choices.name && !choices.justMinecraft && !game.name.simplified().isEmpty();

    if (choices.elapsed && game.startedAt > 0)
        card.startedAt = game.startedAt;
    card.headline = Card::Headline::Details;

    if (choices.justMinecraft) {
        card.details = minecraft;
        if (choices.portalArt)
            card.largeImage = QLatin1String(kArtPortal);
        return card;
    }

    Fill fill;
    fill.name = named ? game.name.simplified() : minecraft;
    fill.version = choices.version ? game.version.simplified() : QString();
    fill.loader = choices.loader ? game.loader.simplified() : QString();
    fill.playtime = choices.playtime ? playedText(game.playedSeconds) : QString();

    QString first = fillTemplate(choices.line1, fill);
    if (first.isEmpty())
        first = fill.name;

    QString second = fillTemplate(choices.line2, fill);
    if (second.isEmpty()) {
        const QString version = says(fill.name, fill.version) ? QString() : fill.version;
        QString what = version;
        if (!says(fill.name, minecraft))
            what = version.isEmpty() ? minecraft : minecraft + QLatin1Char(' ') + version;
        second = joined({ what, says(fill.name, fill.loader) ? QString() : fill.loader, fill.playtime, more });
    }
    card.details = line(first);
    card.state = line(second);
    if (card.state == card.details)
        card.state.clear();

    const QString icon = choices.icon ? publicUrl(game.packIcon, kMaxUrl) : QString();
    if (!icon.isEmpty()) {
        card.largeImage = icon;
        // The pack's own name is worth a tooltip only when the instance is called something else.
        if (named && game.packTitle.simplified().compare(fill.name, Qt::CaseInsensitive) != 0)
            card.largeText = line(game.packTitle);
        if (choices.portalArt) {
            card.smallImage = QLatin1String(kArtPortal);
            card.smallText = QStringLiteral("Portal Launcher");
        }
    } else if (choices.portalArt) {
        card.largeImage = QLatin1String(kArtPortal);
    }

    if (choices.button) {
        card.buttonUrl = publicUrl(game.packPage, kMaxButtonUrl);
        if (!card.buttonUrl.isEmpty())
            card.buttonLabel = clipText(buttonLabelFor(card.buttonUrl), kMaxButtonLabel);
    }
    offerPortal(card, choices);
    return card;
}

Card launcherCard(const Choices& choices, bool away)
{
    Card card;
    card.details = line(away ? QCoreApplication::translate("PortalDiscord", "Idle") : QCoreApplication::translate("PortalDiscord", "Choosing what to play"));
    if (choices.portalArt) {
        card.largeImage = QLatin1String(kArtPortal);
        if (away) {
            card.smallImage = QLatin1String(kArtIdle);
            card.smallText = line(QCoreApplication::translate("PortalDiscord", "Away from the launcher"));
        }
    }
    offerPortal(card, choices);
    return card;
}

bool isAddress(const QString& image)
{
    return image.startsWith(QLatin1String("https://"));
}

}  // namespace

Card cardFor(const Choices& choices, const Situation& now)
{
    // The game started last is the one being played; the others are counted.
    const Game* playing = nullptr;
    int shown = 0;
    for (const Game& game : now.games) {
        if (game.hidden)
            continue;
        shown++;
        if (!playing || game.startedAt >= playing->startedAt)
            playing = &game;
    }
    if (playing)
        return gameCard(choices, *playing, shown - 1);
    // A hidden game runs. Saying "choosing what to play" would be untrue, and silence is what was asked for.
    if (!now.games.isEmpty())
        return {};
    if (!choices.launcher || now.launcher == Launcher::Closed)
        return {};
    return launcherCard(choices, now.launcher == Launcher::Away);
}

QJsonObject activityJson(const Card& card, Dress dress)
{
    if (card.isEmpty())
        return {};
    const bool full = dress == Dress::Full;
    // The first Discord library counted bytes where today's documentation counts characters.
    auto words = [full](const QString& text) { return full ? text : clipText(text, kMaxText, kMaxText - 1); };

    // Type 0 is "Playing".
    QJsonObject activity{ { QStringLiteral("type"), 0 } };
    if (!card.details.isEmpty())
        activity.insert(QStringLiteral("details"), words(card.details));
    if (!card.state.isEmpty())
        activity.insert(QStringLiteral("state"), words(card.state));
    if (card.startedAt > 0)
        activity.insert(QStringLiteral("timestamps"), QJsonObject{ { QStringLiteral("start"), card.startedAt } });

    QJsonObject assets;
    auto picture = [&](const QString& image, const QString& text, const QString& imageKey, const QString& textKey) {
        if (image.isEmpty() || (!full && isAddress(image)))
            return;
        assets.insert(imageKey, image);
        if (!text.isEmpty())
            assets.insert(textKey, words(text));
    };
    picture(card.largeImage, card.largeText, QStringLiteral("large_image"), QStringLiteral("large_text"));
    picture(card.smallImage, card.smallText, QStringLiteral("small_image"), QStringLiteral("small_text"));
    if (!assets.isEmpty())
        activity.insert(QStringLiteral("assets"), assets);

    if (full) {
        // 2: the member list says "Playing" and the first line. 0: the application's name.
        activity.insert(QStringLiteral("status_display_type"), card.headline == Card::Headline::Details && !card.details.isEmpty() ? 2 : 0);
        // The pack's own page first, then Portal's: Discord draws them in this order, and takes no more than two.
        QJsonArray buttons;
        for (const auto& [label, url] : { std::pair{ card.buttonLabel, card.buttonUrl }, std::pair{ card.getLabel, card.getUrl } }) {
            if (!label.isEmpty() && !url.isEmpty() && buttons.size() < kMaxButtons)
                buttons.append(QJsonObject{ { QStringLiteral("label"), label }, { QStringLiteral("url"), url } });
        }
        if (!buttons.isEmpty())
            activity.insert(QStringLiteral("buttons"), buttons);
    }
    return activity;
}

QJsonObject setActivityCommand(const QJsonObject& activity, qint64 processId, const QString& nonce)
{
    QJsonObject args{ { QStringLiteral("pid"), processId } };
    if (!activity.isEmpty())
        args.insert(QStringLiteral("activity"), activity);
    return { { QStringLiteral("cmd"), QStringLiteral("SET_ACTIVITY") }, { QStringLiteral("args"), args }, { QStringLiteral("nonce"), nonce } };
}

QString fillTemplate(const QString& text, const Fill& fill)
{
    QString out = text.simplified();
    const QList<QPair<QString, QString>> values = { { QStringLiteral("{name}"), fill.name.simplified() },
                                                    { QStringLiteral("{version}"), fill.version.simplified() },
                                                    { QStringLiteral("{loader}"), fill.loader.simplified() },
                                                    { QStringLiteral("{playtime}"), fill.playtime.simplified() } };
    // The ones with nothing to say go first, while the rest are still in braces: what is tidied
    // up after them is the person's punctuation and never a part of a pack's name.
    bool dropped = false;
    for (const auto& [key, value] : values) {
        if (!value.isEmpty() || !out.contains(key))
            continue;
        out.remove(key);
        dropped = true;
    }
    if (dropped) {
        static const QRegularExpression hollow(QStringLiteral("\\(\\s*\\)|\\[\\s*\\]"));
        static const QRegularExpression doubled(QStringLiteral("(\\s*[\\x{00B7}|,/\\x{2013}\\x{2014}-])(?:\\s+[\\x{00B7}|,/\\x{2013}\\x{2014}-])+(?=\\s|$)"));
        static const QRegularExpression ends(QStringLiteral("^[\\s\\x{00B7}|,/:\\x{2013}\\x{2014}-]+|[\\s\\x{00B7}|,/:\\x{2013}\\x{2014}-]+$"));
        out.remove(hollow);
        out.replace(doubled, QStringLiteral("\\1"));
        out.remove(ends);
        out = out.simplified();
    }

    // In one pass, so a pack that is itself called "{version}" stays that.
    QString filled;
    qsizetype at = 0;
    while (at < out.size()) {
        bool hit = false;
        if (out.at(at) == QLatin1Char('{')) {
            for (const auto& [key, value] : values) {
                if (QStringView(out).mid(at).startsWith(key)) {
                    filled += value;
                    at += key.size();
                    hit = true;
                    break;
                }
            }
        }
        if (!hit)
            filled += out.at(at++);
    }
    return filled.simplified();
}

QString clipText(const QString& text, int maxChars, int maxBytes)
{
    QString out;
    out.reserve(text.size());
    for (const QChar c : text) {
        // Line breaks and tabs become spaces below; the rest of the control characters have no business in a status.
        if (c.category() != QChar::Other_Control || c.isSpace())
            out.append(c);
    }
    out = out.simplified();
    auto fits = [maxChars, maxBytes](const QString& s) { return s.size() <= maxChars && (maxBytes <= 0 || s.toUtf8().size() <= maxBytes); };
    if (fits(out))
        return out;

    const QString dots = QStringLiteral("\u2026");
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, out);
    // Nothing longer than this can fit, whatever it is made of.
    finder.setPosition(qMin<qsizetype>(out.size(), maxChars));
    qsizetype cut = finder.isAtBoundary() ? finder.position() : finder.toPreviousBoundary();
    while (cut > 0) {
        const QString shorter = out.left(cut).trimmed() + dots;
        if (fits(shorter))
            return shorter;
        cut = finder.toPreviousBoundary();
    }
    return {};
}

QString playedText(qint64 seconds)
{
    const qint64 hours = seconds / 3600;
    return hours > 0 ? QCoreApplication::translate("PortalDiscord", "%1 h played").arg(hours) : QString();
}

QString publicUrl(const QString& text, int maxLength)
{
    const QUrl url(text.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != QLatin1String("https") || url.host().isEmpty() || !url.userInfo().isEmpty())
        return {};
    const QString encoded = QString::fromLatin1(url.toEncoded());
    return encoded.size() <= maxLength ? encoded : QString();
}

bool isApplicationId(const QString& text)
{
    static const QRegularExpression number(QRegularExpression::anchoredPattern(QStringLiteral("[0-9]{17,20}")));
    return number.match(text).hasMatch();
}

}  // namespace PortalDiscord
