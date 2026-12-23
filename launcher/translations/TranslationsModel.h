/* Copyright 2013-2021 MultiMC Contributors
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#pragma once

#include <QAbstractListModel>
#include <QFontDatabase>
#include <QMultiHash>
#include <QStringList>
#include <QVariantList>
#include <memory>
#include <optional>

struct Language;

// The languages Portal speaks, and the one it speaks now.
//
// Portal's own languages (i18n/languages.json, "bundled") are built into the launcher and are complete: the one that
// fits the PC's language is put in before the first window opens, with nothing to download. Every other language
// Prism Launcher's translators made is listed too, with how much of Portal it covers; picking one fetches that one
// file from Prism's translations and nothing else.
//
// The "Language" setting is empty while Portal follows the PC, and holds a language's code once somebody picks one.
class TranslationsModel : public QAbstractListModel {
    Q_OBJECT
   public:
    explicit TranslationsModel(const QString& path, QObject* parent = nullptr);
    ~TranslationsModel() override;

    TranslationsModel(const TranslationsModel&) = delete;
    TranslationsModel& operator=(const TranslationsModel&) = delete;

    // Puts in the PC's language, if Portal has it built in, before the settings are even read: the words of the
    // first moments of a start (a folder that cannot be opened, safe mode) are then in it too. The model takes
    // these over when it is made, and changes nothing when the settings say the same.
    static void installEarly();

    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;  // NOLINT(*-default-arguments)
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;  // NOLINT(*-default-arguments)

    // An empty key follows the PC again.
    bool selectLanguage(QString key) const;
    void updateLanguage(const QString& key);
    QModelIndex selectedIndex() const;
    QString selectedLanguage() const;
    // The language the PC asks for, as Portal would pick it: one of Portal's own, or English.
    QString systemLanguage() const;
    bool followsSystem() const;

    // For the pickers: every language, Portal's own first. Each entry has code, name (in its own language),
    // percent (of Portal's words) and complete.
    QVariantList languageList() const;

    void downloadIndex();
    void setUseSystemLocale(bool useSystemLocale) const;

    // Which of `available` fits the languages a PC asks for (best first, as Qt gives them: de-DE, en-US). `also`
    // names more locales a language covers (pt -> pt_BR). Empty when none fits. Public for the tests.
    static QString bestMatch(const QStringList& wanted, const QStringList& available, const QMultiHash<QString, QString>& also = {});

    // The characters a language is written in, where not every system has them; Any for the rest.
    static QFontDatabase::WritingSystem charactersOf(const QString& code);
    // Whether this system has a font for it. Windows and macOS have one for every language Portal speaks; a small
    // Linux may have none for Chinese, Japanese or Korean, and would show an empty box for every character.
    static bool canShow(const QString& code);
    // The systems' own fonts for it, the best first; none for a language every font can write. Portal's fonts have no
    // Chinese, Japanese or Korean, and the system's stand-in goes by the PC's language: on an English PC one Chinese word
    // came out of two fonts, because a Japanese one has only some of its characters.
    static QStringList fontsOf(const QString& code);
    static void useFontsOf(const QString& code);

   private:
    int columnCount(const QModelIndex& parent) const override;

    QList<Language>::Iterator findLanguage(const QString& key) const;
    std::optional<Language> findLanguageAsOptional(const QString& key) const;
    void loadCatalog();
    void reloadLocalFiles();
    void downloadTranslation(const QString& key);
    void downloadNext();

   private slots:
    void indexReceived();
    void indexFailed(const QString& reason) const;
    void dlFailed(const QString& reason);
    void dlGood();
    void translationDirChanged(const QString& path);

   private: /* data */
    struct Private;
    std::unique_ptr<Private> d;
};
