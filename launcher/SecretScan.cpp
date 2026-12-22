// SPDX-License-Identifier: GPL-3.0-only
#include "SecretScan.h"

#include <QCoreApplication>
#include <QFile>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>

#include <algorithm>
#include <utility>

#include "crashfix/SecretShapes.h"

namespace SecretScan {

namespace {

constexpr auto kAnyCase = QRegularExpression::CaseInsensitiveOption;

QString nameOf(const QString& path)
{
    return path.section(QLatin1Char('/'), -1).toLower();
}

// The ending that says what a file is: that of "common.toml.bak" and of "common.toml.disabled" is "toml".
QString endingOf(QString name)
{
    for (const char* kept : { ".bak", ".old", ".disabled", ".backup", ".orig" }) {
        if (name.endsWith(QLatin1String(kept)))
            name.chop(static_cast<qsizetype>(qstrlen(kept)));
    }
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    return dot < 0 ? QString() : name.mid(dot + 1);
}

// The files a pack is set up with. Its mods read them, so leaving one out can change the pack.
bool belongsToThePack(const QString& path)
{
    static const QSet<QString> folders = { QStringLiteral("config"),       QStringLiteral("defaultconfigs"), QStringLiteral("serverconfig"),
                                           QStringLiteral("kubejs"),       QStringLiteral("scripts"),        QStringLiteral("datapacks"),
                                           QStringLiteral("global_packs"), QStringLiteral("resources"),      QStringLiteral("openloader") };
    const QStringList parts = path.toLower().split(QLatin1Char('/'));
    // In the game folder, or in the game folder of an instance.
    return folders.contains(parts.value(0)) ||
           ((parts.value(0) == QLatin1String("minecraft") || parts.value(0) == QLatin1String(".minecraft")) && folders.contains(parts.value(1)));
}

QString decoded(const QByteArray& bytes)
{
    // Notepad and PowerShell write UTF-16 at times.
    const auto encoding = QStringConverter::encodingForData(bytes);
    if (encoding && *encoding != QStringConverter::Utf8)
        return QStringDecoder(*encoding).decode(bytes);
    return QString::fromUtf8(bytes);
}

// Nearly every file has none of these words, and is done after one walk through it.
bool worthReading(const QByteArray& bytes)
{
    // Every second byte of UTF-16 is a zero, so the words are not found in it.
    if (bytes.startsWith("\xff\xfe") || bytes.startsWith("\xfe\xff"))
        return true;
    // Told by capitals: a JWT, Microsoft's tokens, a private key.
    for (const char* exact : { "eyJ", "Ew", "EW", "M.C", "M.R", "PRIVATE KEY", "$2a$", "$2b$", "$2y$", "ghp_", "gho_", "ghu_", "ghs_", "ghr_",
                               "github_pat_", "mra_", "mrp_", "mro_" }) {
        if (bytes.contains(exact))
            return true;
    }
    const QByteArray lower = bytes.toLower();
    for (const char* word : { "password", "secret", "token", "apikey", "api_key", "api-key", "webhooks/" }) {
        if (lower.contains(word))
            return true;
    }
    return lower.contains("://") && lower.contains('@');
}

struct Place {
    qsizetype at;
    Kind kind;
};

// A setting is a whole word at the start of a line or of an entry, then "=" or ":", then its value:
//   token = "..."     "apiKey": "...",     S:password=...     { secret: ... }
// "item.mymod.token" and "tokenRange" are other words. "rcon.password" is the one with a dot that is a password: that
// of a Minecraft server.
const QRegularExpression& settings()
{
    static const QRegularExpression setting(
        QStringLiteral("(?:^|[{,;])[ \\t]*+(?:-[ \\t]++)?(?:[A-Z]:)?([\"']?)((?:rcon\\.)?password|secret|token|api[_-]?key|access[_-]?token)\\1[ \\t]*+[:=][ \\t]*+"
                       "(?:\"([^\"\\r\\n]*+)\"|'([^'\\r\\n]*+)'|([^\\s\"',;{}\\[\\]()]++))"),
        kAnyCase | QRegularExpression::MultilineOption);
    return setting;
}

// Not a value but a place for one: ${TOKEN}, $TOKEN, %TOKEN%, <your token>, ********, "changeme", "insert-api-key".
bool isExample(const QString& value)
{
    static const QRegularExpression open(QStringLiteral("^(?:[<\\[{].*|\\$\\{.*|\\$[A-Z][A-Z0-9_]*|%[^%]*%|env:.*)$"));
    static const QRegularExpression onlyOne(QStringLiteral("^(.)\\1*$"));
    // Built from nothing but words like these.
    static const QRegularExpression words(
        QStringLiteral("^(?:your|insert|enter|paste|put|replace|change|add|type|with|here|this|not|set|unset|none|null|undefined|empty|disabled|"
                       "enabled|optional|required|example|sample|placeholder|default|dummy|discord|server|client|webhook|twitch|bot|api|url|"
                       "access|token|password|passwd|pass|username|user|secret|value|string|text|key|the|own|and|for|my|me|it|in|to|is|a|x|"
                       "[\\s_.!?-])+$"),
        kAnyCase);
    return value.isEmpty() || open.match(value).hasMatch() || onlyOne.match(value).hasMatch() ||
           (value.size() <= 80 && words.match(value).hasMatch());
}

// What is told by the name of its setting alone has to look the part as well: a pack's "token" can be a coin.
bool fitsItsName(const QString& input, bool password)
{
    const QString value = input.trimmed();
    if (!looksSecret(value))
        return false;
    const bool spaced = value.contains(QLatin1Char(' '));
    if (password) {
        // A sentence for the player to read is no password; a few words may be.
        static const QRegularExpression sentence(QStringLiteral("^[A-Z][a-z]|[.!?:]$"));
        return !spaced || !sentence.match(value).hasMatch();
    }
    // Keys are made by machines: no spaces, and a digit in them unless they are long. "SilverToken", "hidden_room" are names.
    static const QRegularExpression name(QStringLiteral("^[A-Za-z]+(?:[_-][A-Za-z]+)*$"));
    return !spaced && (!name.match(value).hasMatch() || (value.size() >= 24 && !value.contains(QLatin1Char('_')) && !value.contains(QLatin1Char('-'))));
}

// Written for a program and not for a person: a value without quotes is a name or a call there, not a value.
bool isProgram(const QString& ending)
{
    static const QSet<QString> programs = { QStringLiteral("js"), QStringLiteral("mjs"), QStringLiteral("ts"),   QStringLiteral("zs"),
                                            QStringLiteral("py"), QStringLiteral("lua"), QStringLiteral("java"), QStringLiteral("groovy") };
    return programs.contains(ending);
}

}  // namespace

std::optional<Kind> byName(const QString& path)
{
    const QString name = nameOf(path);
    // ".env.example" is there to be handed on.
    static const QRegularExpression example(QStringLiteral("(?:^|[._-])(?:example|sample|template|dist|default)(?:$|[._-])"));
    if ((name == QLatin1String(".env") || name.startsWith(QLatin1String(".env."))) && !example.match(name).hasMatch())
        return Kind::Environment;
    for (const char* key : { "id_rsa", "id_dsa", "id_ecdsa", "id_ed25519", "id_ecdsa_sk", "id_ed25519_sk" }) {
        if (name == QLatin1String(key))
            return Kind::PrivateKey;
    }
    if (name.endsWith(QLatin1String(".ppk")) || name.endsWith(QLatin1String(".p8")))
        return Kind::PrivateKey;
    for (const char* store : { ".jks", ".keystore", ".p12", ".pfx", ".bks", ".kdbx" }) {
        if (name.endsWith(QLatin1String(store)))
            return Kind::KeyStore;
    }
    // This launcher's accounts, those of the launchers it came from, and the official one's.
    if (name == QLatin1String("accounts.json") || name.startsWith(QLatin1String("launcher_accounts")) ||
        name.startsWith(QLatin1String("launcher_msa_credentials")) ||
        (name.startsWith(QLatin1String("sealed-")) && name.endsWith(QLatin1String(".json"))))
        return Kind::Accounts;
    if (name == QLatin1String(".git-credentials") || name == QLatin1String(".netrc") || name == QLatin1String("_netrc") ||
        name == QLatin1String(".pgpass"))
        return Kind::SavedSignIn;
    return std::nullopt;
}

bool isText(const QString& path)
{
    static const QSet<QString> endings = {
        QStringLiteral("json"),   QStringLiteral("json5"),      QStringLiteral("jsonc"),  QStringLiteral("toml"),   QStringLiteral("cfg"),
        QStringLiteral("conf"),   QStringLiteral("config"),     QStringLiteral("ini"),    QStringLiteral("yml"),    QStringLiteral("yaml"),
        QStringLiteral("xml"),    QStringLiteral("properties"), QStringLiteral("txt"),    QStringLiteral("md"),     QStringLiteral("csv"),
        QStringLiteral("log"),    QStringLiteral("snbt"),       QStringLiteral("hocon"),  QStringLiteral("env"),    QStringLiteral("npmrc"),
        QStringLiteral("js"),     QStringLiteral("mjs"),        QStringLiteral("ts"),     QStringLiteral("zs"),     QStringLiteral("lua"),
        QStringLiteral("py"),     QStringLiteral("java"),       QStringLiteral("groovy"), QStringLiteral("sh"),     QStringLiteral("bat"),
        QStringLiteral("cmd"),    QStringLiteral("ps1"),        QStringLiteral("pem"),    QStringLiteral("key"),    QStringLiteral("asc"),
        QStringLiteral("mcfunction"),
    };
    return endings.contains(endingOf(nameOf(path)));
}

bool looksSecret(const QString& input)
{
    const QString value = input.trimmed();
    if (value.size() < 8 || isExample(value))
        return false;
    // 12345678, 1.250.000, 0xFFAABBCC, #FFAABBCC.
    static const QRegularExpression number(QStringLiteral("^(?:[+-]?[0-9][0-9.,_]*[a-z]?|0x[0-9a-f]+|#[0-9a-f]{3,8})$"), kAnyCase);
    // minecraft:gold_ingot, #forge:tokens, kubejs:item/token.
    static const QRegularExpression item(QStringLiteral("^[#@]?[a-z_][a-z0-9_.-]*:[a-z_][a-z0-9_./-]*$"));
    // item.mymod.token, mymod.config.password
    static const QRegularExpression textKey(QStringLiteral("^[a-z_]+(?:\\.[a-z_]+)+$"), kAnyCase);
    // textures/gui/token.png, config/token.txt, https://example.com/token
    static const QRegularExpression place(
        QStringLiteral("^(?:https?://.*|[^\\s]*[/\\\\][^\\s]*\\.[a-z0-9]{1,5}|[\\w-]+\\.(?:png|txt|json|toml|ogg|properties))$"), kAnyCase);
    return !number.match(value).hasMatch() && !item.match(value).hasMatch() && !textKey.match(value).hasMatch() &&
           !place.match(value).hasMatch();
}

std::optional<Found> inText(const QString& path, const QByteArray& bytes)
{
    if (!worthReading(bytes))
        return std::nullopt;
    const QString text = decoded(bytes);
    QList<Place> places;
    const auto every = [&text, &places](const QRegularExpression& shape, Kind kind) {
        QRegularExpressionMatchIterator it = shape.globalMatch(text);
        while (it.hasNext())
            places.append({ it.next().capturedStart(), kind });
    };
    every(SecretShapes::privateKey(), Kind::PrivateKey);
    every(SecretShapes::webhook(), Kind::Webhook);
    every(SecretShapes::discordBot(), Kind::Token);
    for (const QRegularExpression& shape : SecretShapes::tokens())
        every(shape, Kind::Token);
    for (QRegularExpressionMatchIterator it = SecretShapes::passwordInAddress().globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        if (!isExample(match.captured(2)))
            places.append({ match.capturedStart(), Kind::AddressPassword });
    }

    // Names in other languages: "token": "Boss token".
    const QString lower = path.toLower();
    const QString ending = endingOf(nameOf(path));
    if (!lower.contains(QLatin1String("/lang/")) && !lower.contains(QLatin1String("/texts/"))) {
        for (QRegularExpressionMatchIterator it = settings().globalMatch(text); it.hasNext();) {
            const QRegularExpressionMatch match = it.next();
            const bool quoted = !match.hasCaptured(5);
            const QString value = match.captured(match.hasCaptured(3) ? 3 : match.hasCaptured(4) ? 4 : 5);
            const QString name = match.captured(2).toLower();
            const bool password = name.endsWith(QLatin1String("password"));
            if ((quoted || !isProgram(ending)) && fitsItsName(value, password))
                places.append({ match.capturedStart(2), password ? Kind::Password : Kind::Token });
        }
    }
    if (places.isEmpty())
        return std::nullopt;

    std::stable_sort(places.begin(), places.end(), [](const Place& a, const Place& b) { return a.at < b.at; });
    Found found;
    found.path = path;
    found.kind = places.first().kind;
    // One line is one place, also when its value is found by its name and by its looks.
    qsizetype upTo = 0;
    int line = 1;
    int last = 0;
    for (const Place& place : std::as_const(places)) {
        line += static_cast<int>(QStringView(text).mid(upTo, place.at - upTo).count(QLatin1Char('\n')));
        upTo = place.at;
        if (found.line == 0)
            found.line = line;
        else if (line != last)
            found.more++;
        last = line;
    }
    found.mayBeNeeded = belongsToThePack(path);
    return found;
}

std::optional<Memory::Seen> Memory::of(const QString& file) const
{
    const QMutexLocker lock(&m_lock);
    const auto at = m_seen.constFind(file);
    return at == m_seen.constEnd() ? std::nullopt : std::optional<Seen>(*at);
}

void Memory::keep(const QString& file, const Seen& seen)
{
    const QMutexLocker lock(&m_lock);
    m_seen.insert(file, seen);
}

Result scan(const QList<File>& files, const std::atomic_bool* cancel, Memory* memory)
{
    Result result;
    for (const File& one : files) {
        if (cancel && cancel->load()) {
            result.cancelled = true;
            return result;
        }
        if (const std::optional<Kind> kind = byName(one.path)) {
            Found found;
            found.path = one.path;
            found.kind = *kind;
            result.found.append(found);
            continue;
        }
        if (!isText(one.path))
            continue;
        const QFileInfo info(one.file);
        const qint64 size = info.size();
        if (size > kTextLimit) {
            result.notLookedInto.append(one.path);
            continue;
        }
        const QDateTime changed = info.lastModified();
        if (memory) {
            if (const auto seen = memory->of(one.file); seen && seen->size == size && seen->changed == changed) {
                if (seen->found) {
                    result.found.append(*seen->found);
                    // The same file has another path in a pack and in a whole instance.
                    result.found.last().path = one.path;
                }
                continue;
            }
        }
        QFile file(one.file);
        if (!file.open(QIODevice::ReadOnly)) {
            result.notLookedInto.append(one.path);
            continue;
        }
        // It may have grown since its size was asked.
        const QByteArray bytes = file.read(kTextLimit);
        if (file.error() != QFileDevice::NoError) {
            result.notLookedInto.append(one.path);
            continue;
        }
        const std::optional<Found> found = inText(one.path, bytes);
        if (found)
            result.found.append(*found);
        if (memory)
            memory->keep(one.file, { size, changed, found });
    }
    return result;
}

QString id(Kind kind)
{
    switch (kind) {
        case Kind::Environment:
            return QStringLiteral("environment");
        case Kind::PrivateKey:
            return QStringLiteral("privateKey");
        case Kind::KeyStore:
            return QStringLiteral("keyStore");
        case Kind::Accounts:
            return QStringLiteral("accounts");
        case Kind::SavedSignIn:
            return QStringLiteral("savedSignIn");
        case Kind::Token:
            return QStringLiteral("token");
        case Kind::Webhook:
            return QStringLiteral("webhook");
        case Kind::Password:
            return QStringLiteral("password");
        case Kind::AddressPassword:
            return QStringLiteral("addressPassword");
    }
    return {};
}

QString why(const Found& found)
{
    const auto say = [](const char* text) { return QCoreApplication::translate("SecretScan", text); };
    if (found.line <= 0) {
        switch (found.kind) {
            case Kind::Environment:
                return say(QT_TRANSLATE_NOOP("SecretScan", "Programs keep their passwords and keys in this file"));
            case Kind::PrivateKey:
                return say(QT_TRANSLATE_NOOP("SecretScan", "A private key"));
            case Kind::KeyStore:
                return say(QT_TRANSLATE_NOOP("SecretScan", "A store of keys or passwords"));
            case Kind::Accounts:
                return say(QT_TRANSLATE_NOOP("SecretScan", "A launcher keeps its signed-in accounts in this file"));
            default:
                return say(QT_TRANSLATE_NOOP("SecretScan", "Saved sign-ins"));
        }
    }
    QString what;
    switch (found.kind) {
        case Kind::PrivateKey:
            what = say(QT_TRANSLATE_NOOP("SecretScan", "A private key on line %1"));
            break;
        case Kind::Webhook:
            what = say(QT_TRANSLATE_NOOP("SecretScan", "A Discord webhook on line %1: whoever has it can post in the channel"));
            break;
        case Kind::Password:
            what = say(QT_TRANSLATE_NOOP("SecretScan", "What looks like a password on line %1"));
            break;
        case Kind::AddressPassword:
            what = say(QT_TRANSLATE_NOOP("SecretScan", "An address with a password in it on line %1"));
            break;
        default:
            what = say(QT_TRANSLATE_NOOP("SecretScan", "What looks like a sign-in token or key on line %1"));
            break;
    }
    what = what.arg(found.line);
    if (found.more > 0)
        what += QLatin1Char(' ') + QCoreApplication::translate("SecretScan", "(and %n more)", nullptr, found.more);
    return what;
}

}  // namespace SecretScan
