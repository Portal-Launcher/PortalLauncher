// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

/*
 * The settings file of a mod, as values somebody can change one at a time.
 *
 * The file stays the bytes it came as and every value is a place in them, so a change replaces that value and nothing
 * else: comments, order, line ends and whatever is not understood stay as the mod or its author wrote them. What the
 * comments say about a value (its range, what it may be, what it was) comes along, because that is where mods write it.
 *
 * Read are TOML (Forge and NeoForge), JSON with or without comments (most Fabric mods), .properties, and the .cfg of Forge
 * up to 1.12. A file that is none of these, or is damaged, offers no values at all.
 */
namespace ModConfig {

enum class Syntax { None, Toml, Json, Properties, Forge };

// By the name of the file. .cfg is also used for other things; those do not parse.
Syntax syntaxOf(const QString& fileName);

enum class Kind {
    Toggle,
    Whole,
    Decimal,
    Text,
    List,   // plain values, all of one kind
    Other,  // a date, a table in a line, nothing: shown and never written
};

struct Value {
    // The sections it is in and its own name. Unique in a file.
    QStringList path;
    Kind kind = Kind::Other;
    // Without quotes. A list has its items joined with ", ".
    QString text;
    QStringList items;
    // What the items of a list are.
    Kind itemKind = Kind::Text;

    // The comment over it, without the lines that only give the following.
    QString comment;
    std::optional<double> from;
    std::optional<double> to;
    QStringList choices;
    std::optional<QString> fallback;

    // Somewhere under a numbered entry ("[[rule]]"), whose number says little about which one it is.
    bool numbered = false;
    // Plain JSON has no comments, so mods write them as values: "//range": "From 1 to 10". Nothing to change.
    bool remark = false;

    // Where it is: the value itself, and all that belongs to it with its name and comment.
    qsizetype start = 0;
    qsizetype length = 0;
    qsizetype blockStart = 0;
    // How many parts of `path` are the section, the rest is in front of the value.
    int depth = 0;

    QString key() const { return path.join(QChar(0x1f)); }
};

class File {
   public:
    static File parse(const QByteArray& bytes, Syntax syntax);

    bool isValid() const { return m_valid; }
    const QList<Value>& values() const { return m_values; }
    const Value* find(const QString& key) const;
    const QByteArray& bytes() const { return m_bytes; }
    Syntax syntax() const { return m_syntax; }
    QByteArray rawOf(const Value& value) const { return m_bytes.mid(value.start, value.length); }

    // The whole file with this value changed to what was typed, or what is wrong with it. The result is read again before
    // it is given out: unless it says exactly this value and everything else as before, nothing is.
    struct Changed {
        QByteArray bytes;
        QString problem;
        bool ok() const { return problem.isEmpty(); }
    };
    Changed with(const QString& key, const QString& input) const;

    // Whether two values say the same, however they are written.
    static bool same(const Value& one, const Value& other);

   private:
    friend struct Merging;
    friend class TomlReader;
    friend class JsonReader;
    friend class ForgeReader;
    friend class PropertiesReader;

    // A section, to put something into.
    struct Section {
        // With its name and the comment over it.
        qsizetype blockStart = 0;
        // Just behind its closing bracket. TOML has none.
        qsizetype end = 0;
        // Behind the last thing in it.
        qsizetype insertAt = 0;
        // JSON: whether what is put there has to begin with a comma.
        bool comma = false;
    };

    bool index();
    void takeRemarks();

    QByteArray m_bytes;
    Syntax m_syntax = Syntax::None;
    bool m_valid = false;
    QList<Value> m_values;
    QHash<QString, qsizetype> m_byKey;
    QHash<QString, Section> m_sections;
};

// What an update of a pack makes of a file that both it and the player changed. `base` is the pack's file as it was last
// brought, `mine` the one that is here and `theirs` the one that comes.
//
// The result is the pack's new file with every value the player changed put back in. A value the mod added by itself is
// taken along as well, since it may be the player's. Only where the pack now sets something it did not set before, the
// pack's goes in.
struct Merged {
    QByteArray bytes;
    // Values of the player's that are in the result and not in the pack's file.
    int kept = 0;
    // Values that were different here and are the pack's now.
    int given = 0;
};
// Nothing when it cannot be done value by value.
std::optional<Merged> merge(Syntax syntax, const QByteArray& base, const QByteArray& mine, const QByteArray& theirs);

// "maxFogDistance" and "max_fog_distance" as "Max fog distance".
QString titleOf(const QString& name);
// What to call a value, and the sections it is in. "maxSize": { "value": 5 } is one setting called Max size.
QString titleOf(const Value& value);
QStringList sectionsOf(const Value& value);

}  // namespace ModConfig
