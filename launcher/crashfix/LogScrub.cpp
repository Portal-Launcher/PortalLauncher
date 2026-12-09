// SPDX-License-Identifier: GPL-3.0-only
#include "LogScrub.h"

#include <QRegularExpression>

namespace LogScrub {

namespace {

void replaceAll(QString& text, const QRegularExpression& re, const QString& with)
{
    text.replace(re, with);
}

void replaceWord(QString& text, const QString& word, const QString& with)
{
    // Short words would eat into ordinary text ("Al" in "Already"), so only whole words of three letters or more.
    if (word.trimmed().size() < 3)
        return;
    const QRegularExpression re(QStringLiteral("(?<![A-Za-z0-9_])") + QRegularExpression::escape(word.trimmed()) + QStringLiteral("(?![A-Za-z0-9_])"),
                                QRegularExpression::CaseInsensitiveOption);
    text.replace(re, with);
}

}  // namespace

QString scrub(const QString& input, const Known& known)
{
    QString text = input;

    // Sign-in: the token on the command line, in a launch line spelled with commas, as JSON, and as a bare JWT.
    static const QRegularExpression accessArg(QStringLiteral("(--accessToken[ ,=]+)[^\\s,\\]]+"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression accessJson(QStringLiteral("(\"?access_?token\"?\\s*[:=]\\s*\"?)[^\"\\s,}]+"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression session(QStringLiteral("\\(Session ID is [^)]+\\)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression refresh(QStringLiteral("(refresh[_ ]token\\W{0,4})[^\"\\s,}]+"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression bearer(QStringLiteral("(Bearer\\s+)[A-Za-z0-9._~+/=-]+"));
    static const QRegularExpression jwt(QStringLiteral("eyJ[A-Za-z0-9_-]{8,}\\.[A-Za-z0-9_-]{8,}\\.[A-Za-z0-9_-]{8,}"));
    static const QRegularExpression xuid(QStringLiteral("(--xuid[ ,=]+)[^\\s,\\]]+"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression clientId(QStringLiteral("(--clientId[ ,=]+)[^\\s,\\]]+"), QRegularExpression::CaseInsensitiveOption);
    replaceAll(text, accessArg, QStringLiteral("\\1<token>"));
    replaceAll(text, accessJson, QStringLiteral("\\1<token>"));
    replaceAll(text, session, QStringLiteral("(Session ID is <token>)"));
    replaceAll(text, refresh, QStringLiteral("\\1<token>"));
    replaceAll(text, bearer, QStringLiteral("\\1<token>"));
    replaceAll(text, jwt, QStringLiteral("<token>"));
    replaceAll(text, xuid, QStringLiteral("\\1<id>"));
    replaceAll(text, clientId, QStringLiteral("\\1<id>"));

    // The player: the name the game says it is setting, and the name and id on the command line.
    static const QRegularExpression settingUser(QStringLiteral("(Setting user: )\\S+"));
    static const QRegularExpression usernameArg(QStringLiteral("(--username[ ,=]+)[^\\s,\\]]+"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression uuidArg(QStringLiteral("(--uuid[ ,=]+)[^\\s,\\]]+"), QRegularExpression::CaseInsensitiveOption);
    replaceAll(text, settingUser, QStringLiteral("\\1<player>"));
    replaceAll(text, usernameArg, QStringLiteral("\\1<player>"));
    replaceAll(text, uuidArg, QStringLiteral("\\1<id>"));

    // The user folder in paths, with either slash, with spaces written as %20, and on the other systems.
    static const QRegularExpression windowsHome(QStringLiteral("([A-Za-z]:[\\\\/]+(?:Users|Documents and Settings)[\\\\/]+)[^\\\\/\\r\\n\"',;\\]]+"),
                                                QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression unixHome(QStringLiteral("(?<![A-Za-z0-9_])(/(?:home|Users)/)[^/\\r\\n\"',;\\]]+"));
    replaceAll(text, windowsHome, QStringLiteral("\\1<user>"));
    replaceAll(text, unixHome, QStringLiteral("\\1<user>"));

    static const QRegularExpression email(QStringLiteral("[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(?:\\.[A-Za-z0-9-]+)*\\.[A-Za-z]{2,}"));
    replaceAll(text, email, QStringLiteral("<email>"));

    for (const QString& id : known.ids) {
        if (id.size() < 8)
            continue;
        QString plain = id;
        plain.remove(QLatin1Char('-'));
        text.replace(id, QStringLiteral("<id>"), Qt::CaseInsensitive);
        text.replace(plain, QStringLiteral("<id>"), Qt::CaseInsensitive);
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
