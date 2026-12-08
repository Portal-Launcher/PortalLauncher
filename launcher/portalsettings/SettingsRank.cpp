// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsRank.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>

namespace PortalSettings {

namespace {

// How much a word counts by where it is found. A question the row was written to
// answer outranks its own name: "instances" is the instance folders, though the
// library's "Show instances as" has the word in its name.
constexpr double kAnswers = 110;
constexpr double kLabel = 100;
constexpr double kKeywords = 55;
constexpr double kGroup = 45;
constexpr double kDescription = 20;

// How much by how it is found.
constexpr double kWhole = 1.0;
constexpr double kStart = 0.72;
constexpr double kInside = 0.45;
constexpr double kTypo = 0.34;

const QSet<QString>& littleWords()
{
    // What a question is made of besides what it is about: "where are my", "how do i",
    // "change the", "turn off", "i want to".
    static const QSet<QString> words = {
        "a",      "an",      "the",    "my",      "me",     "i",       "to",      "of",       "for",    "in",      "on",
        "off",    "is",      "are",    "where",   "what",   "how",     "do",      "does",     "can",    "change",  "set",
        "turn",   "make",    "switch", "enable",  "disable", "use",    "want",    "more",     "less",   "find",    "get",
        "setting", "settings", "option", "options", "please", "it",    "and",     "or",       "with",   "at",      "be",
        "give",   "add",     "show",   "let",     "which",  "there",   "this",    "that",     "into",   "put",     "go",
        "need",   "should",  "would",  "could",   "so",     "up",      "edit",    "adjust",   "modify", "configure", "pick",
        "choose", "select",  "see",    "look",    "toggle", "your",    "its",     "from",     "by",     "about",   "via",
    };
    return words;
}

// Words that mean the same thing to a person looking for a setting. Both sides of
// a match are read through this, so only one of each needs to be in a row's words.
const QHash<QString, QString>& sameAs()
{
    static const QHash<QString, QString> table = {
        { "launcher", "portal" },   { "ram", "memory" },       { "mem", "memory" },       { "dir", "folder" },
        { "directory", "folder" },  { "delete", "clear" },     { "erase", "clear" },      { "wipe", "clear" },
        { "empty", "clear" },       { "logout", "signout" },   { "signoff", "signout" },  { "login", "signin" },
        { "logon", "signin" },      { "mc", "minecraft" },     { "gui", "interface" },    { "ui", "interface" },
        { "animation", "motion" },  { "animate", "motion" },   { "colour", "color" },     { "grey", "gray" },
        { "licence", "license" },   { "favourite", "favorite" }, { "jre", "java" },       { "jdk", "java" },
        { "javaw", "java" },        { "upgrade", "update" },   { "args", "argument" },    { "arg", "argument" },
        { "env", "environment" },
    };
    return table;
}

// Two words that are often typed as one, read as one either way: "sign out" and "signout" meet.
const QHash<QString, QHash<QString, QString>>& joined()
{
    static const QHash<QString, QHash<QString, QString>> table = {
        { "sign", { { "out", "signout" }, { "in", "signin" } } },
        { "log", { { "out", "signout" }, { "in", "signin" } } },
        { "title", { { "bar", "titlebar" } } },
        { "full", { { "screen", "fullscreen" } } },
        { "play", { { "time", "playtime" } } },
    };
    return table;
}

QString british(QString word)
{
    // colour, behaviour, favour; not "your" or "four".
    if (word.size() >= 5 && word.endsWith(QLatin1String("our")))
        word = word.left(word.size() - 3) + QStringLiteral("or");
    // optimise, optimised, optimising, optimisation.
    static const QRegularExpression ise(QStringLiteral("(.{3,})is(e|ed|es|ing|ation|ations)$"));
    if (const auto m = word.contains(QLatin1String("is")) ? ise.match(word) : QRegularExpressionMatch(); m.hasMatch())
        word = m.captured(1) + QStringLiteral("iz") + m.captured(2);
    // centre, metre.
    if (word.size() >= 5 && word.endsWith(QLatin1String("tre")))
        word = word.left(word.size() - 3) + QStringLiteral("ter");
    return word;
}

// Endings that only make a plural, a tense or an -ing, off. Shorter is fine: both
// sides go through the same steps, and a word found at the start of another counts.
QString bare(QString word)
{
    if (word.size() > 4 && word.endsWith(QLatin1String("ies")))
        return word.left(word.size() - 3) + QLatin1Char('y');
    // "caches" and "matches" cannot be told apart by their letters; only the ones that are always -es here.
    if (word.size() > 4 && (word.endsWith(QLatin1String("sses")) || word.endsWith(QLatin1String("xes"))))
        return word.left(word.size() - 2);
    if (word.size() > 5 && word.endsWith(QLatin1String("ing")))
        return word.left(word.size() - 3);
    if (word.size() > 4 && word.endsWith(QLatin1String("ed")) && !word.endsWith(QLatin1String("eed")))
        return word.left(word.size() - 2);
    if (word.size() > 3 && word.endsWith(QLatin1Char('s')) && !word.endsWith(QLatin1String("ss")) && !word.endsWith(QLatin1String("us")))
        return word.left(word.size() - 1);
    return word;
}

QStringList rawWords(const QString& text)
{
    // By hand rather than with a pattern: every row's words are read on the first letter typed.
    QStringList words;
    QString current;
    for (const QChar c : text) {
        if (c.isLetterOrNumber()) {
            current.append(c.toLower());
        } else if (c == QLatin1Char('\'') || c == QChar(0x2019)) {
            // "Windows'" and "Portal's" read as their word.
            continue;
        } else if (!current.isEmpty()) {
            words.append(current);
            current.clear();
        }
    }
    if (!current.isEmpty())
        words.append(current);
    QStringList out;
    for (int i = 0; i < words.size(); i++) {
        if (i + 1 < words.size()) {
            if (const auto first = joined().constFind(words.at(i)); first != joined().constEnd()) {
                if (const auto both = first->constFind(words.at(i + 1)); both != first->constEnd()) {
                    out.append(both.value());
                    i++;
                    continue;
                }
            }
        }
        out.append(words.at(i));
    }
    return out;
}

struct Field {
    QStringList words;
    // The same without the little words, to see how much of the field a search covers.
    int meaningful = 0;
    double weight = 0;
};

Field field(const QString& text, double weight)
{
    // A row's words are read again for every letter typed, and they do not change, so each
    // text is taken apart once. Only the settings page asks, on the window's thread.
    static QHash<QString, Field> read;
    if (const auto known = read.constFind(text); known != read.constEnd()) {
        Field out = known.value();
        out.weight = weight;
        return out;
    }
    Field out;
    for (const QString& word : rawWords(text)) {
        if (!isLittleWord(word))
            out.meaningful++;
        out.words.append(plainWord(word));
    }
    // Labels made from live values (a path, a count) come and go; past a size the cache starts over.
    if (read.size() > 4000)
        read.clear();
    read.insert(text, out);
    out.weight = weight;
    return out;
}

bool typo(const QString& typed, const QString& word)
{
    if (typed.size() < 4 || word.size() < 3)
        return false;
    const int allowed = typed.size() >= 8 ? 2 : 1;
    if (std::abs(int(typed.size()) - int(word.size())) <= allowed && editDistance(typed, word) <= allowed)
        return true;
    // Half way through typing a long word with a slip in it: "fodler" for "folders".
    return typed.size() >= 5 && word.size() > typed.size() && editDistance(typed, word.left(typed.size())) <= 1;
}

struct Hit {
    double quality = 0;
    int at = -1;
};

Hit find(const QString& typed, const Field& in, bool slips)
{
    Hit best;
    for (int i = 0; i < in.words.size(); i++) {
        const QString& word = in.words.at(i);
        double quality = 0;
        if (word == typed)
            quality = kWhole;
        else if (typed.size() >= 2 && word.startsWith(typed))
            quality = kStart;
        else if (typed.size() >= 3 && word.contains(typed))
            quality = kInside;
        if (quality > best.quality) {
            best = { quality, i };
            if (quality == kWhole)
                return best;
        }
    }
    if (best.quality > 0 || typed.size() < 4 || !slips)
        return best;
    // Only when the word is nowhere as typed: a slip of one letter. A slip is rarely in the
    // first two letters both, which keeps this from comparing against every word there is.
    for (int i = 0; i < in.words.size(); i++) {
        const QString& word = in.words.at(i);
        if (word.size() < 3 || (word.at(0) != typed.at(0) && word.at(1) != typed.at(1)))
            continue;
        if (typo(typed, word))
            return { kTypo, i };
    }
    return best;
}
}  // namespace

bool isLittleWord(const QString& word)
{
    return littleWords().contains(word);
}

QString plainWord(const QString& word)
{
    // The same few hundred words come up for every row on every search.
    static QHash<QString, QString> known;
    if (const auto hit = known.constFind(word); hit != known.constEnd())
        return hit.value();
    QString out = word.toLower();
    if (const auto same = sameAs().constFind(out); same != sameAs().constEnd())
        return same.value();
    out = british(bare(british(out)));
    if (const auto same = sameAs().constFind(out); same != sameAs().constEnd())
        out = same.value();
    if (known.size() > 20000)
        known.clear();
    known.insert(word, out);
    return out;
}

QStringList plainWords(const QString& text)
{
    QStringList out;
    for (const QString& word : rawWords(text))
        out.append(plainWord(word));
    return out;
}

RankQuery rankQuery(const QString& typed)
{
    RankQuery query;
    query.typed = typed;
    const QStringList raw = rawWords(typed);
    for (const QString& word : raw) {
        if (isLittleWord(word))
            continue;
        const QString plain = plainWord(word);
        if (!plain.isEmpty() && !query.words.contains(plain))
            query.words.append(plain);
    }
    // A search made only of little words ("off") still looks for them.
    if (query.words.isEmpty()) {
        for (const QString& word : raw) {
            const QString plain = plainWord(word);
            if (!plain.isEmpty() && !query.words.contains(plain))
                query.words.append(plain);
        }
    }
    return query;
}

int editDistance(const QString& a, const QString& b)
{
    // Three rows of the table are enough: a swap looks two back.
    const int n = a.size();
    const int m = b.size();
    std::vector<int> older(m + 1), prev(m + 1), cur(m + 1);
    for (int j = 0; j <= m; j++)
        prev[j] = j;
    for (int i = 1; i <= n; i++) {
        cur[0] = i;
        for (int j = 1; j <= m; j++) {
            const int cost = a.at(i - 1) == b.at(j - 1) ? 0 : 1;
            cur[j] = std::min({ prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost });
            if (i > 1 && j > 1 && a.at(i - 1) == b.at(j - 2) && a.at(i - 2) == b.at(j - 1))
                cur[j] = std::min(cur[j], older[j - 2] + 1);
        }
        std::swap(older, prev);
        std::swap(prev, cur);
    }
    return prev[m];
}

double rankScore(const RankFields& row, const RankQuery& query, bool slips)
{
    if (query.isEmpty())
        return 0;
    const Field fields[] = { field(row.answers, kAnswers), field(row.label, kLabel), field(row.keywords, kKeywords), field(row.group, kGroup),
                             field(row.description, kDescription) };
    constexpr int kFields = 5;

    // Where each word is in each field.
    QList<std::array<Hit, kFields>> hits;
    double total = 0;
    for (const QString& word : query.words) {
        std::array<Hit, kFields> each;
        double best = 0;
        for (int f = 0; f < kFields; f++) {
            each[f] = find(word, fields[f], slips);
            best = std::max(best, each[f].quality * fields[f].weight);
        }
        // Every word has to be there somewhere.
        if (best <= 0)
            return 0;
        total += best;
        hits.append(each);
    }

    // All the words in one place, and in the order typed, beat the same words spread about.
    double together = 0;
    for (int f = 0; f < kFields; f++) {
        bool all = true;
        bool ordered = true;
        bool adjacent = query.words.size() > 1;
        for (int w = 0; w < hits.size(); w++) {
            const Hit& hit = hits.at(w)[f];
            if (hit.quality <= 0) {
                all = false;
                break;
            }
            if (w > 0) {
                const int before = hits.at(w - 1)[f].at;
                ordered = ordered && hit.at > before;
                adjacent = adjacent && hit.at == before + 1;
            }
        }
        if (!all)
            continue;
        double bonus = fields[f].weight * 0.3;
        if (ordered && query.words.size() > 1)
            bonus += fields[f].weight * 0.1;
        if (adjacent)
            bonus += fields[f].weight * 0.1;
        together = std::max(together, bonus);
    }
    total += together;

    // A name the search covers all of is the tightest answer: "Proxy" before "Proxy server".
    const Field& label = fields[1];
    if (label.meaningful > 0) {
        int whole = 0;
        for (const auto& each : hits) {
            if (each[1].quality >= kWhole)
                whole++;
        }
        total += 15.0 * std::min(1.0, double(whole) / label.meaningful);
        if (whole == label.meaningful && whole == query.words.size())
            total += 25;
    }
    return total;
}

}  // namespace PortalSettings
