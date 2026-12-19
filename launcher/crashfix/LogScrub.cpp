// SPDX-License-Identifier: GPL-3.0-only
#include "LogScrub.h"

#include <QDir>
#include <QRegularExpression>

namespace LogScrub {

namespace {

constexpr auto kAnyCase = QRegularExpression::CaseInsensitiveOption;

struct Rule {
    QRegularExpression find;
    QString with;
};

void replaceWord(QString& text, const QString& word, const QString& with)
{
    // Short words would eat into ordinary text ("Al" in "Already"), so only whole words of three letters or more.
    // A person called "user" must not change the marks put in before.
    if (word.trimmed().size() < 3)
        return;
    const QRegularExpression re(QStringLiteral("(?<![A-Za-z0-9_<])") + QRegularExpression::escape(word.trimmed()) +
                                QStringLiteral("(?![A-Za-z0-9_])"),
                                kAnyCase);
    text.replace(re, with);
}

// Everything that can be used to act as the person. The rules are written so that a long run of
// letters without an end (a picture written out as text, say) is walked over once and not once per
// letter, and so that what is already hidden ("<token>") is left as it is.
const QList<Rule>& tokenRules()
{
    static const QString no = QStringLiteral("(?!<|(?:null|none|not|true|false|missing|invalid|expired)\\b)");
    static const QString value = QStringLiteral("[^\"\\\\\\s,;}&)\\]]+");
    static const QList<Rule> rules = {
        // On the command line, and in a launch line spelled with commas.
        { QRegularExpression(QStringLiteral("(--(?:accessToken|refreshToken|clientToken|session|sessionId)[ ,=]++)(?!<)[^\\s,\\]]+"),
                             kAnyCase),
          QStringLiteral("\\1<token>") },
        // As JSON (also inside a string, where the quotes carry a backslash), as a property and in an address.
        // What only says that there is no token stays readable.
        { QRegularExpression(QStringLiteral("((?:access|refresh|session|client|auth|id|user|xbl|xsts)[_ -]?token\\\\*\"?\\s*[:=]\\s*+\\\\*+\"?+)") + no + value,
                             kAnyCase),
          QStringLiteral("\\1<token>") },
        { QRegularExpression(QStringLiteral("(\\bsession[_ -]?id\\\\*\"?\\s*(?:\\bis\\b|[:=])\\s*+\\\\*+\"?+)") + no + value, kAnyCase),
          QStringLiteral("\\1<token>") },
        // The session of older versions: token, then the player's id.
        { QRegularExpression(QStringLiteral("\\btoken:[A-Za-z0-9._-]{8,}+:[0-9a-fA-F-]{32,36}")), QStringLiteral("<token>") },
        { QRegularExpression(QStringLiteral("(\\b(?:Authorization|X-[A-Za-z-]{0,40}(?:Token|Key|Session))\\\\*\"?\\s*:\\s*+\\\\*+\"?+)(?!<)[^\\r\\n\"\\\\]+"), kAnyCase),
          QStringLiteral("\\1<token>") },
        { QRegularExpression(QStringLiteral("(\\bCookie\\\\*\"?\\s*:\\s*+\\\\*+\"?+)[^\\s=<\"]+=[^\\r\\n\"\\\\]+"), kAnyCase),
          QStringLiteral("\\1<token>") },
        { QRegularExpression(QStringLiteral("(\\bBearer\\s+)[A-Za-z0-9._~+/=-]{8,}+"), kAnyCase), QStringLiteral("\\1<token>") },
        { QRegularExpression(QStringLiteral("\\bXBL3\\.0 x=[^\\s\"',<]+")), QStringLiteral("XBL3.0 x=<token>") },
        // Tokens that can be told by their shape: a JWT, Microsoft's two, and the keys of GitHub, Modrinth and CurseForge.
        { QRegularExpression(QStringLiteral("eyJ[A-Za-z0-9_-]{8,}+\\.[A-Za-z0-9_-]{8,}+(?:\\.[A-Za-z0-9_-]*+)*")),
          QStringLiteral("<token>") },
        { QRegularExpression(QStringLiteral("(?<![A-Za-z0-9+/])E[wW][A-Za-z0-9+/]{120,}+={0,2}")), QStringLiteral("<token>") },
        { QRegularExpression(QStringLiteral("\\bM\\.[CR]\\d{2,4}_[A-Za-z0-9.!*$_-]{20,}+")), QStringLiteral("<token>") },
        { QRegularExpression(QStringLiteral("\\b(?:gh[pousr]_[A-Za-z0-9]{20,}+|github_pat_\\w{20,}+|mr[apo]_[A-Za-z0-9]{20,}+)")),
          QStringLiteral("<token>") },
        { QRegularExpression(QStringLiteral("\\$2[aby]\\$10\\$[./A-Za-z0-9]{50,}+")), QStringLiteral("<token>") },
        // A name and password in front of an address.
        { QRegularExpression(QStringLiteral("(://[^\\s/:@<]++:)[^\\s/@<]++@")), QStringLiteral("\\1<token>@") },
        { QRegularExpression(QStringLiteral("(--(?:xuid|clientId)[ ,=]++)(?!<)[^\\s,\\]]+"), kAnyCase), QStringLiteral("\\1<id>") },
    };
    return rules;
}

const QList<Rule>& homeRules()
{
    // The folder after Users or home is the person's name. On Windows it may hold a few spaces when
    // the path goes on behind it; otherwise the name ends at the first space, so the rest of a
    // sentence is never taken for a name.
    static const QString slash = QStringLiteral("(?:[\\\\/]|%5C|%2F)");
    static const QString word = QStringLiteral("(?:(?!%5C|%2F)[^\\\\/\\s\"',;:*?<>|()\\[\\]{}])+");
    static const QList<Rule> rules = {
        { QRegularExpression(QStringLiteral("([A-Za-z](?::|%3A)") + slash +
                             QStringLiteral("+(?:Users|Documents(?: |%20)and(?: |%20)Settings)") + slash +
                                 QStringLiteral("+)") + word + QStringLiteral("(?:(?: ") + word + QStringLiteral("){1,3}(?=") + slash +
                                     QStringLiteral("))?"),
                             kAnyCase),
          QStringLiteral("\\1<user>") },
        // Linux, macOS, and a Windows drive seen from WSL, Cygwin or Git Bash.
        { QRegularExpression(QStringLiteral("(?<![A-Za-z0-9_.-])((?:/var|/usr|/private|(?:/mnt|/cygdrive)?/[a-z])?/(?:home|Users)/+)") +
                             word),
          QStringLiteral("\\1<user>") },
        { QRegularExpression(QStringLiteral("(?<![A-Za-z0-9_.-])(/(?:run/)?media/)") + word + QStringLiteral("(?=/)")),
          QStringLiteral("\\1<user>") },
    };
    return rules;
}

// A home folder in a place of its own ("D:\Profiles\ann"), however its slashes are written.
void hideHome(QString& text, const QString& home)
{
    const QStringList parts = QDir::fromNativeSeparators(home).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    // A home that is a whole drive names nobody.
    if (parts.size() < 2)
        return;
    QStringList escaped;
    for (const QString& part : parts.mid(0, parts.size() - 1))
        escaped.append(QRegularExpression::escape(part));
    static const QString slashes = QStringLiteral("(?:[\\\\/]+|%5C|%2F)");
    const QString start = home.startsWith(QLatin1Char('/')) ? QStringLiteral("/") : QString();
    const QRegularExpression re(QStringLiteral("(") + start + escaped.join(slashes) + slashes + QStringLiteral(")") +
                                QRegularExpression::escape(parts.last()) +
                                    QStringLiteral("(?![A-Za-z0-9_.-])"),
                                kAnyCase);
    text.replace(re, QStringLiteral("\\1<user>"));
}

}  // namespace

Known ofThisPc()
{
    Known known;
    for (const char* name : { "USERNAME", "USER", "LOGNAME", "COMPUTERNAME" }) {
        const QString value = qEnvironmentVariable(name);
        if (!value.isEmpty() && !known.people.contains(value))
            known.people.append(value);
    }
    known.homes = { QDir::homePath() };
    return known;
}

QString hide(const QString& input, const Known& known)
{
    QString text = input;
    for (const QString& secret : known.secrets) {
        // "0" and "-" stand for no token at all.
        if (secret.size() >= 8)
            text.replace(secret, QStringLiteral("<token>"));
    }
    for (const Rule& rule : tokenRules())
        text.replace(rule.find, rule.with);
    for (const QString& home : known.homes)
        hideHome(text, home);
    for (const Rule& rule : homeRules())
        text.replace(rule.find, rule.with);
    static const QRegularExpression email(QStringLiteral("(?<![A-Za-z0-9._%+-])[A-Za-z0-9._%+-]++@(?:[A-Za-z0-9-]++\\.)+[A-Za-z]{2,}"));
    text.replace(email, QStringLiteral("<email>"));
    return text;
}

QString scrub(const QString& input, const Known& known)
{
    QString text = hide(input, known);

    // The player: the name the game says it is setting, and the name and id on the command line.
    static const QRegularExpression settingUser(QStringLiteral("(Setting user: )\\S+"));
    static const QRegularExpression usernameArg(QStringLiteral("(--username[ ,=]+)[^\\s,\\]]+"), kAnyCase);
    static const QRegularExpression uuidArg(QStringLiteral("(--uuid[ ,=]+)[^\\s,\\]]+"), kAnyCase);
    text.replace(settingUser, QStringLiteral("\\1<player>"));
    text.replace(usernameArg, QStringLiteral("\\1<player>"));
    text.replace(uuidArg, QStringLiteral("\\1<id>"));

    for (const QString& id : known.ids) {
        if (id.size() < 8)
            continue;
        QString plain = id;
        plain.remove(QLatin1Char('-'));
        text.replace(id, QStringLiteral("<id>"), Qt::CaseInsensitive);
        text.replace(plain, QStringLiteral("<id>"), Qt::CaseInsensitive);
        // The game writes it with dashes, the account has it without.
        if (plain.size() == 32) {
            for (const int at : { 20, 16, 12, 8 })
                plain.insert(at, QLatin1Char('-'));
            text.replace(plain, QStringLiteral("<id>"), Qt::CaseInsensitive);
        }
    }
    for (const QString& name : known.names)
        replaceWord(text, name, QStringLiteral("<player>"));
    for (const QString& person : known.people)
        replaceWord(text, person, QStringLiteral("<user>"));
    return text;
}

QString fit(const QString& text, int maxLines)
{
    if (maxLines <= 0)
        return text;
    const QStringList lines = text.split(QLatin1Char('\n'));
    if (lines.size() <= maxLines)
        return text;
    // Two fifths from the start, where the loader lists the mods; the rest from the end, where it crashed.
    const int head = maxLines * 2 / 5;
    const int tail = maxLines - head - 4;
    QStringList out = lines.mid(0, head);
    out << QString() << QStringLiteral("[%1 lines left out here to fit the paste service]").arg(lines.size() - head - tail) << QString();
    out += lines.mid(lines.size() - tail);
    return out.join(QLatin1Char('\n'));
}

}  // namespace LogScrub
