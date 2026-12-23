// SPDX-License-Identifier: GPL-3.0-only
#include "LogScrub.h"

#include <QDir>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSet>
#include <QSysInfo>

#include <algorithm>
#include <functional>
#include <utility>

#include "PrivateServers.h"
#include "SecretShapes.h"

namespace LogScrub {

namespace {

constexpr auto kAnyCase = QRegularExpression::CaseInsensitiveOption;

struct Rule {
    QRegularExpression find;
    QString with;
};

// Names of accounts on a PC that name nobody, and are words of the log itself: "net.minecraft.client", "the
// user", "admin rights". Taking them out would only make the log unreadable.
bool namesNobody(const QString& word)
{
    static const QStringList generic = { QStringLiteral("user"),     QStringLiteral("users"),     QStringLiteral("admin"),
                                         QStringLiteral("administrator"), QStringLiteral("owner"), QStringLiteral("guest"),
                                         QStringLiteral("default"),  QStringLiteral("root"),      QStringLiteral("minecraft"),
                                         QStringLiteral("player"),   QStringLiteral("test"),      QStringLiteral("home"),
                                         QStringLiteral("java"),     QStringLiteral("game"),      QStringLiteral("server"),
                                         QStringLiteral("client"),   QStringLiteral("local"),     QStringLiteral("system"),
                                         QStringLiteral("public"),   QStringLiteral("desktop"),   QStringLiteral("windows") };
    return generic.contains(word, Qt::CaseInsensitive);
}

void replaceWord(QString& text, const QString& word, const QString& with)
{
    // Short words would eat into ordinary text ("Al" in "Already"), so only whole words of three letters or more.
    // A person called "user" must not change the marks put in before.
    const QString plain = word.trimmed();
    if (plain.size() < 3)
        return;
    // A whole word, and not a part of a name in the code: "ann" stays in "com.ann.mod" and in "ann.Mod", and goes
    // from "D:\ann\saves" and from "ann." at the end of a sentence.
    const QRegularExpression re(QStringLiteral("(?<![A-Za-z0-9_$<])(?<![A-Za-z0-9_$]\\.)") + QRegularExpression::escape(plain) +
                                    QStringLiteral("(?![A-Za-z0-9_$])(?!\\.[A-Za-z0-9_$])"),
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
    static const QList<Rule> named = {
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
        // As a property and in an address, also with a word in front ("play_session=").
        { QRegularExpression(QStringLiteral("((?<![A-Za-z0-9])(?:[A-Za-z0-9]{1,40}[_-])?session\\\\*\"?\\s*=\\s*+\\\\*+\"?+)") + no + value, kAnyCase),
          QStringLiteral("\\1<token>") },
        // What a sign-in with a code waits for.
        { QRegularExpression(QStringLiteral("(\\bdevice_code\\\\*\"?\\s*[:=]\\s*+\\\\*+\"?+)") + no + value, kAnyCase), QStringLiteral("\\1<token>") },
        // The session of older versions: token, then the player's id.
        { QRegularExpression(QStringLiteral("\\btoken:[A-Za-z0-9._-]{8,}+:[0-9a-fA-F-]{32,36}")), QStringLiteral("<token>") },
        { QRegularExpression(QStringLiteral("(\\b(?:Authorization|X-[A-Za-z-]{0,40}(?:Token|Key|Session))\\\\*\"?\\s*:\\s*+\\\\*+\"?+)(?!<)[^\\r\\n\"\\\\]+"), kAnyCase),
          QStringLiteral("\\1<token>") },
        { QRegularExpression(QStringLiteral("(\\bCookie\\\\*\"?\\s*:\\s*+\\\\*+\"?+)[^\\s=<\"]+=[^\\r\\n\"\\\\]+"), kAnyCase),
          QStringLiteral("\\1<token>") },
        { QRegularExpression(QStringLiteral("(\\bBearer\\s+)[A-Za-z0-9._~+/=-]{8,}+"), kAnyCase), QStringLiteral("\\1<token>") },
        { QRegularExpression(QStringLiteral("\\bXBL3\\.0 x=[^\\s\"',<]+")), QStringLiteral("XBL3.0 x=<token>") },
    };
    static const QList<Rule> rest = {
        { SecretShapes::webhook(), QStringLiteral("<token>") },
        { SecretShapes::discordBot(), QStringLiteral("<token>") },
        { SecretShapes::passwordInAddress(), QStringLiteral("\\1<token>@") },
        { QRegularExpression(QStringLiteral("(--(?:xuid|clientId)[ ,=]++)(?!<)[^\\s,\\]]+"), kAnyCase), QStringLiteral("\\1<id>") },
        // The keys the launcher gives Portal's agent in the game, in the launch line.
        { QRegularExpression(QStringLiteral("(\\b(?:gate|world)=)[0-9A-Fa-f]{32}(?![0-9A-Fa-f])")), QStringLiteral("\\1<token>") },
        // Any other token, ticket or secret given a value, also without a word in front ("token=", "Ticket: ").
        // Last, so that the rules above keep the more exact marks.
        // A word is only ever started at its first letter, so a long one is walked once.
        { QRegularExpression(QStringLiteral("((?<![A-Za-z0-9])[A-Za-z0-9]*?[_-]?(?:token|ticket|secret)\\\\*\"?\\s*[:=]\\s*+\\\\*+\"?+)") + no + value,
                             kAnyCase),
          QStringLiteral("\\1<token>") },
    };
    // Those that are told by their name first, then those told by their shape: each keeps the more exact mark.
    static const QList<Rule> rules = [] {
        QList<Rule> all = named;
        for (const QRegularExpression& shape : SecretShapes::tokens())
            all.append(Rule{ shape, QStringLiteral("<token>") });
        all.append(rest);
        return all;
    }();
    return rules;
}

// A number up to 255. Four of them are an address, or the version of a mod ("jei 15.20.0.106").
const QString kOctet = QStringLiteral("(?:25[0-5]|2[0-4][0-9]|1[0-9][0-9]|[1-9]?[0-9])");

const QRegularExpression& fourNumbers()
{
    static const QRegularExpression v4(QStringLiteral("(?<![A-Za-z0-9_.-])(") + kOctet + QStringLiteral(")(?:\\.") + kOctet +
                                       QStringLiteral("){3}(?![A-Za-z0-9_-])(?!\\.[0-9])"));
    return v4;
}

// True where four numbers can only be an address: behind a slash ("example.com/203.0.113.7"), or with a port after them
// (":25565", and ", 25565" as the game writes it).
bool addressForSure(const QString& text, qsizetype start, qsizetype end)
{
    static const QRegularExpression port(QStringLiteral("^(?::[0-9]|, ?[0-9]{4,5}(?![0-9.]))"));
    return (start > 0 && text.at(start - 1) == QLatin1Char('/')) || port.match(text.mid(end, 8)).hasMatch();
}

// The parts of a log where a loader or a crash report lists the mods, one on each line: "Loading 2 mods:" with
// "- jei 15.20.0.106" under it, and "Fabric Mods:" with "jei: Just Enough Items 15.20.0.106".
QList<std::pair<qsizetype, qsizetype>> modLists(const QString& text)
{
    static const QRegularExpression head(QStringLiteral("\\b(?:Loading [0-9]+ mods?|(Fabric Mods)):[ \\t]*\\r?\\n"));
    static const QRegularExpression ofLoader(QStringLiteral("^[ \\t]+(?:- |[|\\\\]-+ ?)[a-z][a-z0-9_-]+ "));
    static const QRegularExpression ofReport(QStringLiteral("^\\t\\t+[a-z][a-z0-9_-]+: "));
    QList<std::pair<qsizetype, qsizetype>> lists;
    QRegularExpressionMatchIterator it = head.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        const QRegularExpression& entry = match.hasCaptured(1) ? ofReport : ofLoader;
        const qsizetype from = match.capturedEnd();
        qsizetype to = from;
        while (to < text.size() && entry.match(text.mid(to, 100)).hasMatch()) {
            const qsizetype end = text.indexOf(QLatin1Char('\n'), to);
            to = end < 0 ? text.size() : end + 1;
        }
        if (to > from)
            lists.append(std::pair<qsizetype, qsizetype>(from, to));
    }
    return lists;
}

// Tells whether a place is on a line of the chat. Asked from the front to the back, so that no line is read twice.
class ChatLines {
   public:
    explicit ChatLines(const QString& text) : m_text(text) {}

    bool has(qsizetype at)
    {
        if (at >= m_end) {
            const qsizetype start = at > 0 ? m_text.lastIndexOf(QLatin1Char('\n'), at - 1) + 1 : 0;
            const qsizetype stop = m_text.indexOf(QLatin1Char('\n'), at);
            m_end = stop < 0 ? m_text.size() : stop;
            m_chat = QStringView(m_text).mid(start, m_end - start).contains(QLatin1String("[CHAT]"));
        }
        return m_chat;
    }

   private:
    const QString& m_text;
    qsizetype m_end = 0;
    bool m_chat = false;
};

// The versions of four numbers a log names where nothing but a version can stand: in the name of a mod's file, in the
// loader's list or table of mods, right after the word "version", and in a range open to one side ("[15.2.0.27,)").
// Only these very numbers are left alone, everything else that looks like an address is taken for one. What somebody says in
// the chat makes no version: "my server version 203.0.113.7" is an address.
QSet<QString> versionsIn(const QString& text)
{
    QSet<QString> versions;
    static const QRegularExpression inFile(QStringLiteral("(?<=-)") + kOctet + QStringLiteral("(?:\\.") + kOctet + QStringLiteral("){3}(?=\\.jar\\b)"));
    QRegularExpressionMatchIterator files = inFile.globalMatch(text);
    ChatLines chatOfFiles(text);
    while (files.hasNext()) {
        const QRegularExpressionMatch match = files.next();
        if (!chatOfFiles.has(match.capturedStart()))
            versions.insert(match.captured(0));
    }

    static const QRegularExpression afterTheWord(QStringLiteral("(?<!\\bip )\\bversions?(?: between)?(?: ?[:=] ?| )[\"']?$"), kAnyCase);
    static const QRegularExpression openEnd(QStringLiteral("^, ?[)\\]]"));
    // More of a line than this is not a line of a list, and is not looked at again for each match on it.
    constexpr qsizetype kLook = 400;
    const auto lists = modLists(text);
    qsizetype list = 0;
    ChatLines chat(text);
    QRegularExpressionMatchIterator it = fourNumbers().globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        const qsizetype start = match.capturedStart();
        const qsizetype end = match.capturedEnd();
        if (addressForSure(text, start, end) || chat.has(start))
            continue;
        QString before = text.mid(std::max<qsizetype>(0, start - kLook), std::min(start, kLook));
        before = before.mid(before.lastIndexOf(QLatin1Char('\n')) + 1);
        QString after = text.mid(end, kLook);
        if (const qsizetype stop = after.indexOf(QLatin1Char('\n')); stop >= 0)
            after.truncate(stop);
        while (list < lists.size() && lists.at(list).second <= start)
            list++;
        const QString rest = after.trimmed();
        const bool listed = list < lists.size() && lists.at(list).first <= start && (rest.isEmpty() || rest.startsWith(QLatin1String("via ")));
        const bool inTable = before.trimmed().endsWith(QLatin1Char('|')) && rest.startsWith(QLatin1Char('|')) &&
                             (before.contains(QLatin1String(".jar")) || after.contains(QLatin1String(".jar")));
        const bool ranged = ((before.endsWith(QLatin1Char('[')) || before.endsWith(QLatin1Char('('))) && openEnd.match(after).hasMatch()) ||
                            (before.endsWith(QLatin1String("(,")) && (after.startsWith(QLatin1Char(')')) || after.startsWith(QLatin1Char(']'))));
        if (listed || inTable || ranged || afterTheWord.match(before.right(32)).hasMatch())
            versions.insert(match.captured(0));
    }
    return versions;
}

// An address on the internet or on the person's network, as an uploaded log is read by anybody who has its link.
// What is this PC to itself (127.0.0.1, ::1, 0.0.0.0) says nothing and stays.
void hideAddresses(QString& text)
{
    // a run of hex digits and colons with at least two colons, then asked whether it really is an address
    static const QRegularExpression v6(QStringLiteral("(?<![A-Za-z0-9_:.])[0-9A-Fa-f]{0,4}(?::[0-9A-Fa-f]{0,4}){2,7}(?![A-Za-z0-9_:.])"));
    const auto replaceEach = [&text](const QRegularExpression& re, const std::function<bool(const QRegularExpressionMatch&)>& hidden) {
        QString out;
        qsizetype from = 0;
        QRegularExpressionMatchIterator it = re.globalMatch(text);
        while (it.hasNext()) {
            const QRegularExpressionMatch match = it.next();
            if (!hidden(match))
                continue;
            out += QStringView(text).mid(from, match.capturedStart() - from);
            out += QStringLiteral("<ip>");
            from = match.capturedEnd();
        }
        if (from == 0)
            return;
        out += QStringView(text).mid(from);
        text = out;
    };
    const QSet<QString> versions = versionsIn(text);
    replaceEach(fourNumbers(), [&text, &versions](const QRegularExpressionMatch& match) {
        const QString address = match.captured(0);
        if (match.capturedView(1) == QLatin1String("127") || address == QLatin1String("0.0.0.0"))
            return false;
        return !versions.contains(address) || addressForSure(text, match.capturedStart(), match.capturedEnd());
    });
    replaceEach(v6, [](const QRegularExpressionMatch& match) {
        const QString address = match.captured(0);
        if (!address.contains(QLatin1String("::")) && address.count(QLatin1Char(':')) != 7)
            return false;
        const QHostAddress parsed(address);
        return parsed.protocol() == QAbstractSocket::IPv6Protocol && !parsed.isLoopback() && parsed != QHostAddress::AnyIPv6;
    });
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

// A server the person keeps private, in every way a log writes it: "play.example.com", "play.example.com., 25565",
// "play.example.com/203.0.113.7:25565" and the question for its real address.
void hideServer(QString& text, const QString& host)
{
    const QString plain = host.trimmed();
    // This PC to itself, and a word too short to be told from any other, name nobody.
    if (plain.size() < 4 || plain.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0 || plain == QLatin1String("127.0.0.1") ||
        plain == QLatin1String("0.0.0.0"))
        return;
    const QRegularExpression re(QStringLiteral("(?<![A-Za-z0-9_.-])(?:_minecraft\\._tcp\\.)?") + QRegularExpression::escape(plain) +
                                    QStringLiteral("(?![A-Za-z0-9_-])(?!\\.[A-Za-z0-9_-])(?:\\.?/(?:[0-9]{1,3}\\.){3}[0-9]{1,3})?"),
                                kAnyCase);
    text.replace(re, QStringLiteral("<server>"));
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
#ifndef Q_OS_WIN
    // Linux and macOS set no variable for the PC's name. A log has it whole ("anns-mac.local") or without the ending.
    const QString machine = QSysInfo::machineHostName();
    for (const QString& name : { machine, machine.section(QLatin1Char('.'), 0, 0) }) {
        if (!name.isEmpty() && name.compare(QLatin1String("localhost"), Qt::CaseInsensitive) != 0 && !known.people.contains(name))
            known.people.append(name);
    }
#endif
    known.homes = { QDir::homePath() };
    known.servers = PrivateServers::hosts();
    return known;
}

namespace {
// A Discord bot's token has no word in it to look for, only its two dots six letters apart.
bool dotsOfABot(const QString& input)
{
    if (input.size() < 58)
        return false;
    for (qsizetype at = input.indexOf(QLatin1Char('.'), 23); at >= 0 && at + 7 < input.size(); at = input.indexOf(QLatin1Char('.'), at + 1)) {
        if (input.at(at + 7) == QLatin1Char('.'))
            return true;
    }
    return false;
}
}  // namespace

QString secrets(const QString& input)
{
    // Every rule above needs one of these words first. A line without any is let through without a single expression run,
    // which is nearly every line the launcher writes.
    static const QLatin1String needles[] = {
        QLatin1String("token"),  QLatin1String("session"), QLatin1String("authorization"), QLatin1String("key"),
        QLatin1String("cookie"), QLatin1String("bearer"),  QLatin1String("xbl3.0"),        QLatin1String("eyj"),
        QLatin1String("m.c"),    QLatin1String("m.r"),     QLatin1String("ghp_"),          QLatin1String("gho_"),
        QLatin1String("ghu_"),   QLatin1String("ghs_"),    QLatin1String("ghr_"),          QLatin1String("github_pat_"),
        QLatin1String("mra_"),   QLatin1String("mrp_"),    QLatin1String("mro_"),          QLatin1String("$2"),
        QLatin1String("@"),      QLatin1String("xuid"),    QLatin1String("clientid"),      QLatin1String("gate="),
        QLatin1String("world="), QLatin1String("ticket"),  QLatin1String("secret"),        QLatin1String("webhooks/"),
        QLatin1String("device_code"),
    };
    bool suspicious = input.size() >= 120 && (input.contains(QLatin1String("Ew")) || input.contains(QLatin1String("EW")));
    for (const QLatin1String& needle : needles) {
        if (suspicious)
            break;
        suspicious = input.contains(needle, Qt::CaseInsensitive);
    }
    if (!suspicious && !dotsOfABot(input))
        return input;
    QString text = input;
    for (const Rule& rule : tokenRules())
        text.replace(rule.find, rule.with);
    return text;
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
    for (const QString& server : known.servers)
        hideServer(text, server);
    for (const QString& home : known.homes)
        hideHome(text, home);
    for (const Rule& rule : homeRules())
        text.replace(rule.find, rule.with);
    // Not a module in a stack frame ("netty.transport@4.1.82.Final/io.netty..."): a version after the @, or a
    // path going on behind it, is not an address.
    static const QRegularExpression email(QStringLiteral(
        "(?<![A-Za-z0-9._%+/-])[A-Za-z0-9._%+-]++@(?![0-9]++\\.[0-9])(?:[A-Za-z0-9-]++\\.)+[A-Za-z]{2,}(?![A-Za-z0-9/-])"));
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
    for (const QString& person : known.people) {
        // in a path such a name is gone already, with the home folder it names
        if (!namesNobody(person.trimmed()))
            replaceWord(text, person, QStringLiteral("<user>"));
    }
    hideAddresses(text);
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
