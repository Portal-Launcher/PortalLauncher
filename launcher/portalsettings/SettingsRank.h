// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// How well a settings row answers what a person typed, as one number: higher is
// a better answer, 0 is no answer at all. The settings page orders its sections
// and rows by it, the command palette ranks its settings by it, and the tests
// hold it to a table of real questions.
//
// What counts, from most to least:
//  - where a word is found: a question the row says it answers, then its name,
//    then its keywords, then the name of its group, then its description
//  - how it is found: the whole word, then the start of a word, then inside a
//    word, then with one letter wrong
//  - all the words in one place, in the order they were typed
//
// Small words carry no weight ("where are my", "how do i", "change the"), plural
// and British forms meet their plain ones ("instances", "colour"), and a typo
// still finds the row, under any exact match.
namespace PortalSettings {

// What a search looks for: the words that carry meaning, in the order typed, in
// the plain form both sides are reduced to.
struct RankQuery {
    QString typed;
    QStringList words;
    bool isEmpty() const { return words.isEmpty(); }
};

RankQuery rankQuery(const QString& typed);

// The plain form of one word: lower case, British spellings to American, and
// endings that only make a plural or a tense taken off.
QString plainWord(const QString& word);

// The words of a text in their plain form, little words included (they are only
// dropped from what is typed).
QStringList plainWords(const QString& text);

// Whether a word is one that only says how a person asks.
bool isLittleWord(const QString& word);

struct RankFields {
    // Questions the row is the answer to, written by whoever made the row.
    QString answers;
    QString label;
    QString keywords;
    QString group;
    QString description;
};

// With `slips` off a word has to be there as typed. The command palette asks that way
// first: "cozy" there is somebody's modpack, not a slip of the finger for "copy".
double rankScore(const RankFields& row, const RankQuery& query, bool slips = true);

// Letters that differ between two words, with two letters swapped counted once.
int editDistance(const QString& a, const QString& b);

}  // namespace PortalSettings
