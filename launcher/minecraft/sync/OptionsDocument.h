// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - settings sync
 *
 *  A settings file we may only touch with tweezers. The file is kept as the
 *  bytes it came with, and every value is a span inside those bytes. Changing
 *  a value replaces its span and nothing else, so line order, unknown keys,
 *  broken lines, line endings and the last newline all survive untouched.
 */
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

namespace Sync {

class OptionsDocument {
   public:
    enum class Syntax {
        ColonLines,  // options.txt, optionsof.txt: key:value, split at the first colon
        Properties,  // iris.properties, optionsshaders.txt: key=value, # comments
        Json,        // sodium-options.json: keys are dotted paths, values raw JSON tokens
    };

    OptionsDocument() = default;
    static OptionsDocument parse(const QByteArray& bytes, Syntax syntax);

    /** False only for JSON that does not scan; such a file offers no keys. */
    bool isValid() const { return m_valid; }
    /** Nothing but whitespace, which is what a never-started instance looks like. */
    bool isBlank() const;

    /** Each key once, in the order the file first mentions it. */
    const QStringList& keys() const { return m_keys; }
    bool contains(const QString& key) const { return m_last.contains(key); }

    /** With duplicate keys the last line wins, as it does in the game. */
    QString value(const QString& key) const;
    QByteArray rawValue(const QString& key) const;
    /** Same answer as `value(key) == expected`, without building the string when the two are equal. */
    bool hasValue(const QString& key, const QString& expected) const;

    /** Replaces the value the game would read. False when the key is absent: we never add one. */
    bool setValue(const QString& key, const QString& value);

    const QByteArray& toBytes() const { return m_bytes; }
    int malformedLines() const { return m_malformed; }

   private:
    struct Entry {
        QString key;
        qsizetype start = 0;
        qsizetype length = 0;
    };

    void scanLines();
    void scanColonLine(qsizetype begin, qsizetype end);
    void scanPropertiesLine(qsizetype begin, qsizetype end, bool& continued);
    void scanJson();
    void index();

    QByteArray m_bytes;
    Syntax m_syntax = Syntax::ColonLines;
    QList<Entry> m_entries;
    QHash<QString, qsizetype> m_last;
    QStringList m_keys;
    int m_malformed = 0;
    bool m_valid = true;
};

}  // namespace Sync
