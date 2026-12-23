// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

// How the settings search reads what a person types, and what every row of a
// pane answers to. The page, the command palette and the tests all go through
// here, so "where are my instances" finds the same rows everywhere.
namespace PortalSettings {

// The words of a query that carry meaning: lower case, without the little
// words of a sentence ("where", "my", "turn", "off"), and without a plural
// ending, so "checks" finds "check". A query made only of little words keeps
// them all, so typing "off" alone still searches for it.
QStringList searchWords(const QString& query);

// Whether every word is somewhere in the text. The text is matched as it is,
// lower case, so a word may stand inside a longer one.
bool matchesAll(const QString& text, const QStringList& words);

struct SearchRow {
    // Questions the row is written to answer ("answers" in its file).
    QString answers;
    QString label;
    // The label as the file has it, when the one above is a translation of it.
    QString written;
    QString description;
    QString keywords;
    // The name of the group the row sits in, if it has one.
    QString group;
    QStringList keys;
    // What has to be there for the row to be on the page ("searchNeeds"), when it isn't always.
    QString needs;
    // Said by the row itself ("advanced: true").
    bool advanced = false;

    // Everything the row can be found by, lower case.
    QString hay() const;
};

// What Qt.platform.os says on this system.
QString thisSystem();

// Every row of one pane file, read from its source: the first literal of the
// label, every literal of the description and keywords, the keys it binds.
// A row whose label is not written out (one made by a Repeater) is known by the first
// question it answers, and left out when it answers none.
// `system` is what Qt.platform.os says here ("windows", "osx", "linux"): of a sentence written for each system only
// that one's is read, and a row another system alone has is left out.
// `translate` gives a text of the file in the language the page is in; without it the rows are as written.
QList<SearchRow> paneRows(const QString& source, const QString& system = thisSystem(), const std::function<QString(const QString&)>& translate = {});

}  // namespace PortalSettings
