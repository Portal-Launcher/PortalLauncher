// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

// What Discord is told, worked out without Discord: from what the launcher knows and what the
// person chose to the card friends see, and from the card to the JSON that goes over the pipe.
// Nothing here opens a socket, reads a setting or looks at the clock, so the settings page
// draws its preview with the same functions and the tests can hold every rule.
namespace PortalDiscord {

// Discord shows at most this much of a line, and refuses one that is shorter than two characters.
inline constexpr int kMaxText = 128;
// A picture or a link on a picture.
inline constexpr int kMaxUrl = 256;
inline constexpr int kMaxButtonUrl = 512;
inline constexpr int kMaxButtonLabel = 32;
inline constexpr int kMaxButtons = 2;
// The second button: where somebody who sees the card and has no Portal gets it. A short link of the website's own, so
// the site can tell a visit that came from a Discord card from any other.
inline constexpr const char* kGetPortalUrl = "https://portallauncher.com/dc";

// The names the pictures have in Discord's developer portal, under Rich Presence, Art Assets.
inline constexpr const char* kArtPortal = "portal";
inline constexpr const char* kArtIdle = "idle";

struct Choices {
    // Only that Minecraft is being played. Wins over every switch below that would say more.
    bool justMinecraft = false;
    // Also while no game runs.
    bool launcher = true;
    bool name = true;
    bool version = true;
    bool loader = true;
    bool elapsed = true;
    bool playtime = false;
    bool icon = true;
    bool button = true;
    // A second button that takes friends without Portal to its website.
    bool getPortal = true;
    // The person's own words for the two lines; empty for Portal's.
    QString line1;
    QString line2;
    // The Discord application in use carries Portal's pictures. Somebody's own application does not.
    bool portalArt = true;
};

struct Game {
    QString name;
    QString version;
    // "Fabric"; empty for plain Minecraft.
    QString loader;
    // The modpack's name, square picture and public page, when it came from a site that has them.
    QString packTitle;
    QString packIcon;
    QString packPage;
    // When the game came up, in seconds since the epoch.
    qint64 startedAt = 0;
    // Seconds played before this session.
    qint64 playedSeconds = 0;
    // "Hide from Discord" is on for this instance.
    bool hidden = false;
};

enum class Launcher { Closed, Open, Away };

struct Situation {
    // Oldest first.
    QList<Game> games;
    Launcher launcher = Launcher::Closed;
};

struct Card {
    // Which line the member list shows after "Playing".
    enum class Headline { App, Details };

    QString details;
    QString state;
    // The name of an uploaded picture, or an https address.
    QString largeImage;
    QString largeText;
    QString smallImage;
    QString smallText;
    QString buttonLabel;
    QString buttonUrl;
    // "Get Portal Launcher"; on the card after the pack's button.
    QString getLabel;
    QString getUrl;
    qint64 startedAt = 0;
    Headline headline = Headline::App;

    // Nothing is shown at all.
    bool isEmpty() const { return details.isEmpty() && state.isEmpty(); }
    bool operator==(const Card&) const = default;
};

Card cardFor(const Choices& choices, const Situation& now);

// How much of a card is sent. Plain is what goes out after Discord refused the full one: two
// lines, the time and uploaded pictures, which every version of it has taken.
enum class Dress { Full, Plain };

// The card as Discord's activity object; empty for an empty card.
QJsonObject activityJson(const Card& card, Dress dress = Dress::Full);
// The command around it. An empty activity takes the status down.
QJsonObject setActivityCommand(const QJsonObject& activity, qint64 processId, const QString& nonce);

// The person's words with {name}, {version}, {loader} and {playtime} filled in. One that has nothing
// to say takes the separator or the brackets around it along. Anything else in braces stays as typed.
struct Fill {
    QString name;
    QString version;
    QString loader;
    QString playtime;
};
QString fillTemplate(const QString& text, const Fill& fill);

// One line of at most maxChars UTF-16 units, and at most maxBytes of UTF-8 when that is given. Never cuts through an emoji.
QString clipText(const QString& text, int maxChars = kMaxText, int maxBytes = 0);
// "42 h played"; empty under an hour, which is not worth a word.
QString playedText(qint64 seconds);
// The address, when Discord can be given it: https, with a host, no sign-in in it, and not too long.
QString publicUrl(const QString& url, int maxLength);
// An application ID is a plain number of 17 to 20 digits.
bool isApplicationId(const QString& text);

}  // namespace PortalDiscord
