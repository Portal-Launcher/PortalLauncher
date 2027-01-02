// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QQmlPropertyMap>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include "tasks/Task.h"

class QTimer;

namespace Portal {

// The launcher settings that need no code of their own: one value each, read
// and written through the table in portalsettings/SettingsCatalog. Every key of
// that table is a property here ("Settings.more.requestTimeout"), so a row in
// the page binds to it like to any other, and writing it saves it at once
// under the id the classic window uses.
//
// The few settings around them that are lists or actions sit here too: the
// variables set for the game, a test of the chosen Java, an offline account.
class SettingsMore : public QQmlPropertyMap {
    Q_OBJECT
    Q_PROPERTY(QVariantMap defaults READ defaults CONSTANT)
    Q_PROPERTY(QStringList changedKeys READ changedKeys NOTIFY changed)
    // { key: "basic" | "advanced" }, for these keys and for the rows the page builds by hand.
    Q_PROPERTY(QVariantMap levels READ levels CONSTANT)
    // [{ name, value }], by name.
    Q_PROPERTY(QVariantList environment READ environment NOTIFY changed)
    // Fonts with letters of one width, for the game log. Found on another thread, since asking
    // Windows about every family takes most of a second; until then only the one in use is listed.
    Q_PROPERTY(QStringList fixedFonts READ fixedFonts NOTIFY fixedFontsChanged)
    // idle, running, good or bad, and what the test found in a sentence.
    Q_PROPERTY(QString javaTestState READ javaTestState NOTIFY javaTestChanged)
    Q_PROPERTY(QString javaTestText READ javaTestText NOTIFY javaTestChanged)
    // True while the PC is being searched for Java installations.
    Q_PROPERTY(bool javaSearching READ javaSearching NOTIFY javaSearchChanged)
    // The keys whose new value only counts from the next start, and that were changed since this one.
    Q_PROPERTY(QStringList restartKeys READ restartKeys NOTIFY changed)
    // { key: sentence } for a value that cannot work as it stands: a folder on a drive that is
    // not there, a program that is gone. Worked out on a worker thread after every change.
    Q_PROPERTY(QVariantMap problems READ problems NOTIFY problemsChanged)

   public:
    explicit SettingsMore(QObject* parent = nullptr);

    QVariantMap defaults() const { return m_defaults; }
    QStringList changedKeys() const;
    QVariantMap levels() const;
    QVariantList environment() const;
    QStringList fixedFonts();
    QString javaTestState() const { return m_javaTestState; }
    QString javaTestText() const { return m_javaTestText; }
    bool javaSearching() const { return m_javaSearch != nullptr; }
    QStringList restartKeys() const;
    QVariantMap problems() const { return m_problems; }

    // The keys that wait for a restart, whatever their value.
    static const QStringList& restartOnly();

    Q_INVOKABLE void reset(const QString& key);
    // Sets one variable for every game. Returns what is wrong with the name, or nothing.
    Q_INVOKABLE QString setEnvironment(const QString& name, const QString& value);
    Q_INVOKABLE void removeEnvironment(const QString& name);
    // The system pickers, for a setting that holds a folder or a program.
    Q_INVOKABLE void browseFolder(const QString& key);
    Q_INVOKABLE void browseProgram(const QString& key);
    // Starts the Java at `path` with the memory and arguments set here, and says whether it runs.
    Q_INVOKABLE void testJava(const QString& path);
    // Looks for Java installations on this PC. It starts each one it finds to ask its version.
    Q_INVOKABLE void findJava();
    // An account that never signs in, for playing alone or on a LAN. Returns what stops it, or nothing.
    Q_INVOKABLE QString addOfflineAccount(const QString& name);
    // What is wrong with a name for an offline account; nothing when it is fine.
    static QString offlineNameProblem(const QString& name);

   signals:
    void changed();
    void javaTestChanged();
    void javaSearchChanged();
    // A search for Java has finished, so the lists of installations can be read again.
    void javaFound();
    void fixedFontsChanged();
    void problemsChanged();

   protected:
    QVariant updateValue(const QString& key, const QVariant& input) override;

   private:
    void load(const QString& key);
    void store(const QString& key, const QVariant& stored);
    void applied(const QString& key);
    void setJavaTest(const QString& state, const QString& text);
    void dropOldJavaTest();
    void listFixedFonts();
    void checkPaths();
    void pathsChecked(const QVariantMap& problems);

    QVariantMap m_defaults;
    QVariantMap m_problems;
    QTimer* m_checkTimer = nullptr;
    bool m_checking = false;
    bool m_checkAgain = false;
    QString m_javaTestState = QStringLiteral("idle");
    QString m_javaTestText;
    Task::Ptr m_javaTest;
    // What Java was last tested with, and the program to test once a test that no longer counts is through.
    QStringList m_javaTestedWith;
    QString m_javaTestNext;
    Task::Ptr m_javaSearch;
    QStringList m_fixedFonts;
    bool m_fontsAsked = false;
};

}  // namespace Portal
