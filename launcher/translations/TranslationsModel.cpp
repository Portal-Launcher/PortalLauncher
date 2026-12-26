// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2022 flowln <flowlnlnln@gmail.com>
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "TranslationsModel.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>
#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "FileSystem.h"

#include "POTranslator.h"
#include "WaitingTranslator.h"

#include "Application.h"
#include "settings/SettingsObject.h"

static constexpr QLatin1String g_defaultLangCode("en_US");

namespace {
// Portal offers a language once it is this complete, and not before: a window that is half one language and half English
// reads worse than English alone. A little under all of it, so a sentence added since does not take the language away.
constexpr double CompletePercent = 90.0;

// Qt's own words come in a file per module; these are the ones Portal's windows show.
const QStringList QtModules = { QStringLiteral("qtbase"), QStringLiteral("qtdeclarative"), QStringLiteral("qtwebengine") };

QStringList systemWanted()
{
    // The display languages the person set, best first (Windows' list, macOS's order, LANGUAGE on Linux).
    QStringList wanted = QLocale::system().uiLanguages(QLocale::TagSeparator::Underscore);
    wanted.removeIf([](const QString& code) { return !TranslationsModel::canShow(code); });
    return wanted;
}

QJsonObject builtInJson(const QString& name)
{
    QFile file(QStringLiteral(":/i18n/%1").arg(name));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}
}  // namespace

struct Language {
    Language() = default;

    explicit Language(QString _key) : key(std::move(_key)), locale(key) {}

    QString languageName() const
    {
        if (!name.isEmpty())
            return name;
        QString result = locale.nativeLanguageName();
        if (result.isEmpty()) {
            result = key;
        }
        return result;
    }

    double percentTranslated() const
    {
        if (bundled && total == 0)
            return 100.0;
        if (total == 0)
            return 0.0;
        return 100.0 * static_cast<double>(translated) / static_cast<double>(total);
    }

    bool complete() const { return percentTranslated() >= CompletePercent; }

    QString key;
    QLocale locale;
    // from i18n/languages.json
    QString name;
    bool bundled = false;
    // how much of Portal it covers, from i18n/launcher/status.json
    unsigned translated = 0;
    unsigned total = 0;

    // Somebody working on this translation put a .po file beside the launcher.
    bool localFile = false;
};

namespace {
// The translators put in for one language, in the order Qt asks them: the last one first.
struct Installed {
    QString code;
    std::vector<std::unique_ptr<QTranslator>> translators;

    void remove()
    {
        for (auto& t : translators)
            QCoreApplication::removeTranslator(t.get());
        translators.clear();
        code.clear();
    }
};

// What installEarly() put in, for the model to take over.
Installed& early()
{
    static Installed installed;
    return installed;
}

bool put(Installed& into, std::unique_ptr<QTranslator> translator)
{
    if (!translator || translator->isEmpty() || !QCoreApplication::installTranslator(translator.get()))
        return false;
    into.translators.push_back(std::move(translator));
    return true;
}

std::unique_ptr<QTranslator> loaded(const QString& file)
{
    auto t = std::make_unique<WaitingTranslator>();
    if (!t->load(file))
        return nullptr;
    return t;
}

// English goes in under every language: it holds English's plural forms ("1 mod", "%Ln mods"), and it is what a
// string a language has not translated yet falls back to. Qt's words, then Portal's own for the language, go over it.
void putBuiltIn(Installed& into, const QString& code)
{
    put(into, loaded(QStringLiteral(":/i18n/launcher/en_US.qm")));
    if (code == g_defaultLangCode)
        return;
    for (const QString& module : QtModules) {
        if (!put(into, loaded(QStringLiteral(":/i18n/qt/%1_%2.qm").arg(module, code))))
            put(into, loaded(QLibraryInfo::path(QLibraryInfo::TranslationsPath) + QStringLiteral("/%1_%2.qm").arg(module, code)));
    }
    put(into, loaded(QStringLiteral(":/i18n/launcher/%1.qm").arg(code)));
}

struct Catalog {
    QList<Language> languages;
    QMultiHash<QString, QString> also;
};

// Every language Portal offers, from the two files built into it: those that are finished. The others in the list are
// there for translators to start from. Read in well under a millisecond.
Catalog readCatalog()
{
    Catalog catalog;
    const QJsonObject registry = builtInJson(QStringLiteral("languages.json"));
    const QJsonObject status = builtInJson(QStringLiteral("status.json")).value(QStringLiteral("languages")).toObject();
    for (const QJsonValue& value : registry.value(QStringLiteral("languages")).toArray()) {
        const QJsonObject entry = value.toObject();
        Language lang(entry.value(QStringLiteral("code")).toString());
        if (lang.key.isEmpty())
            continue;
        lang.name = entry.value(QStringLiteral("name")).toString();
        lang.bundled = entry.value(QStringLiteral("launcher")).toString() == QLatin1String("bundled");
        const QJsonObject counts = status.value(lang.key).toObject();
        lang.translated = static_cast<unsigned>(counts.value(QStringLiteral("translated")).toInt());
        lang.total = static_cast<unsigned>(counts.value(QStringLiteral("total")).toInt());
        for (const QJsonValue& alias : entry.value(QStringLiteral("also")).toArray())
            catalog.also.insert(alias.toString(), lang.key);
        if (lang.key == g_defaultLangCode || (lang.bundled && lang.complete()))
            catalog.languages.append(lang);
    }
    if (std::ranges::none_of(catalog.languages, [](const Language& l) { return l.key == g_defaultLangCode; })) {
        Language english(g_defaultLangCode);
        english.bundled = true;
        catalog.languages.prepend(english);
    }
    return catalog;
}

QStringList codesOf(const QList<Language>& languages)
{
    QStringList codes;
    for (const Language& l : languages)
        codes.append(l.key);
    return codes;
}
}  // namespace

QFontDatabase::WritingSystem TranslationsModel::charactersOf(const QString& code)
{
    const QLocale locale(code);
    switch (locale.language()) {
        case QLocale::Chinese:
            return locale.script() == QLocale::TraditionalChineseScript ? QFontDatabase::TraditionalChinese : QFontDatabase::SimplifiedChinese;
        case QLocale::Japanese:
            return QFontDatabase::Japanese;
        case QLocale::Korean:
            return QFontDatabase::Korean;
        default:
            return QFontDatabase::Any;
    }
}

bool TranslationsModel::canShow([[maybe_unused]] const QString& code)
{
#ifdef Q_OS_LINUX
    const auto characters = charactersOf(code);
    if (characters == QFontDatabase::Any)
        return true;
    const QStringList families = QFontDatabase::families(characters);
    return std::any_of(families.begin(), families.end(), [](const QString& family) { return !QFontDatabase::isPrivateFamily(family); });
#else
    return true;
#endif
}

QStringList TranslationsModel::fontsOf(const QString& code)
{
    switch (charactersOf(code)) {
        case QFontDatabase::SimplifiedChinese:
            return { "Microsoft YaHei UI", "Microsoft YaHei", "PingFang SC", "Hiragino Sans GB", "Noto Sans CJK SC", "Noto Sans SC",
                     "Source Han Sans SC", "WenQuanYi Micro Hei" };
        case QFontDatabase::TraditionalChinese:
            return { "Microsoft JhengHei UI", "Microsoft JhengHei", "PingFang TC", "Noto Sans CJK TC", "Noto Sans TC", "Source Han Sans TC" };
        case QFontDatabase::Japanese:
            return { "Yu Gothic UI", "Meiryo UI", "Hiragino Sans", "Noto Sans CJK JP", "Noto Sans JP", "Source Han Sans JP", "IPAPGothic" };
        case QFontDatabase::Korean:
            return { "Malgun Gothic", "Apple SD Gothic Neo", "Noto Sans CJK KR", "Noto Sans KR", "Source Han Sans KR", "NanumGothic" };
        default:
            return {};
    }
}

void TranslationsModel::useFontsOf(const QString& code)
{
    // The fonts belong to the window; without one there is nothing to set up.
    if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        return;
    QStringList here = fontsOf(code);
    here.removeIf([](const QString& family) { return !QFontDatabase::hasFamily(family); });
    for (const auto script : { QChar::Script_Han, QChar::Script_Hiragana, QChar::Script_Katakana, QChar::Script_Hangul, QChar::Script_Common })
        QFontDatabase::setApplicationFallbackFontFamilies(script, here);
}

QString TranslationsModel::bestMatch(const QStringList& wanted, const QStringList& available, const QMultiHash<QString, QString>& also)
{
    for (const QString& tag : wanted) {
        const QString name = QString(tag).replace('-', '_');
        if (available.contains(name))
            return name;
        // Chinese in traditional characters does not read the simplified: a language only stands in for a locale
        // written in its own script, so zh_TW keeps looking.
        const QLocale want(name);
        if (want.language() == QLocale::C || want.language() == QLocale::AnyLanguage)
            continue;
        // a locale a language says it covers, itself or by its language alone (pt_PT -> pt -> pt_BR)
        for (const QString& alias : { name, name.section('_', 0, 0) }) {
            for (const QString& code : also.values(alias))
                if (available.contains(code) && QLocale(code).script() == want.script())
                    return code;
        }
        // The same language in the same script: es_MX reads es, en_GB reads en_US.
        for (const QString& code : available) {
            const QLocale have(code);
            if (have.language() == want.language() && have.script() == want.script())
                return code;
        }
    }
    return {};
}

void TranslationsModel::installEarly()
{
    QElapsedTimer timer;
    timer.start();
    const Catalog catalog = readCatalog();
    QString code = bestMatch(systemWanted(), codesOf(catalog.languages), catalog.also);
    if (code.isEmpty())
        code = g_defaultLangCode;
    Installed& installed = early();
    installed.remove();
    putBuiltIn(installed, code);
    installed.code = code;
    useFontsOf(code);
    QLocale::setDefault(QLocale(code));
    qInfo() << "Language from this PC:" << code << "ready in" << timer.elapsed() << "ms";
}

struct TranslationsModel::Private {
    QDir m_dir;

    QList<Language> m_languages;
    QMultiHash<QString, QString> m_also;

    QString m_selectedLanguage = g_defaultLangCode;
    bool m_followSystem = true;
    Installed m_installed;

    QFileSystemWatcher* watcher = nullptr;
};

TranslationsModel::TranslationsModel(const QString& path, QObject* parent) : QAbstractListModel(parent)
{
    d = std::make_unique<Private>();
    d->m_dir.setPath(path);
    loadCatalog();
    reloadLocalFiles();

    // What installEarly() put in is this model's now; a matching setting keeps it as it is.
    d->m_installed = std::move(early());
    early() = Installed{};

    const QString saved = APPLICATION->settings()->get("Language").toString();
    // One of Prism Launcher's partly translated languages, from when Portal still offered them: the PC's from now on.
    if (!saved.isEmpty() && findLanguage(saved) == d->m_languages.end())
        APPLICATION->settings()->set("Language", QString());
    selectLanguage(saved);

    d->watcher = new QFileSystemWatcher(this);
    connect(d->watcher, &QFileSystemWatcher::directoryChanged, this, &TranslationsModel::translationDirChanged);
    if (FS::ensureFolderPathExists(path))
        d->watcher->addPath(d->m_dir.canonicalPath());
}

TranslationsModel::~TranslationsModel() = default;

void TranslationsModel::loadCatalog()
{
    Catalog catalog = readCatalog();
    // By name, the way they are written.
    std::ranges::stable_sort(catalog.languages, [](const Language& a, const Language& b) { return QString::localeAwareCompare(a.languageName(), b.languageName()) < 0; });
    beginResetModel();
    d->m_languages = catalog.languages;
    d->m_also = catalog.also;
    endResetModel();
}

void TranslationsModel::translationDirChanged(const QString& path)
{
    qDebug() << "Translations folder changed:" << path;
    const auto before = findLanguageAsOptional(d->m_selectedLanguage);
    const bool hadFile = before && before->localFile;
    reloadLocalFiles();
    // a file for the language in use came in, changed or went: read it again
    if (auto lang = findLanguageAsOptional(d->m_selectedLanguage); lang && (lang->localFile || hadFile)) {
        d->m_installed.code.clear();
        selectLanguage(d->m_followSystem ? QString() : d->m_selectedLanguage);
    }
}

void TranslationsModel::reloadLocalFiles()
{
    for (Language& l : d->m_languages)
        l.localFile = false;
    for (const auto& entry : d->m_dir.entryInfoList({ "*.po" }, QDir::Files | QDir::NoDotAndDotDot)) {
        if (auto found = findLanguage(entry.baseName()); found != d->m_languages.end())
            found->localFile = true;
    }
    emit dataChanged(index(0, 0), index(d->m_languages.size() - 1, 1));
}

namespace {
enum class Column : std::uint8_t { Language, Completeness };
}

QVariant TranslationsModel::data(const QModelIndex& index, const int role) const
{
    if (!index.isValid()) {
        return {};
    }

    const int row = index.row();
    const auto column = static_cast<Column>(index.column());

    if (row < 0 || row >= d->m_languages.size()) {
        return {};
    }

    auto& lang = d->m_languages[row];
    switch (role) {
        case Qt::DisplayRole: {
            switch (column) {
                case Column::Language: {
                    return lang.languageName();
                }
                case Column::Completeness: {
                    return QString("%1%").arg(QLocale().toString(lang.percentTranslated(), 'f', 0));
                }
            }
            return {};
        }
        case Qt::ToolTipRole: {
            return tr("%1:\n%2 translated\n%3 fuzzy\n%4 total")
                .arg(lang.key, QString::number(lang.translated), QString::number(0), QString::number(lang.total));
        }
        case Qt::UserRole:
            return lang.key;
        default:
            return {};
    }
}

QVariant TranslationsModel::headerData(int section, const Qt::Orientation orientation, const int role) const
{
    auto column = static_cast<Column>(section);
    if (role == Qt::DisplayRole) {
        switch (column) {
            case Column::Language: {
                return tr("Language");
            }
            case Column::Completeness: {
                return tr("Completeness");
            }
        }
    } else if (role == Qt::ToolTipRole) {
        switch (column) {
            case Column::Language: {
                return tr("The native language name.");
            }
            case Column::Completeness: {
                return tr("Completeness is the percentage of fully translated strings, not counting automatically guessed ones.");
            }
        }
    }
    return QAbstractListModel::headerData(section, orientation, role);
}

int TranslationsModel::rowCount([[maybe_unused]] const QModelIndex& parent) const
{
    return d->m_languages.size();
}

int TranslationsModel::columnCount([[maybe_unused]] const QModelIndex& parent) const
{
    return 2;
}

QList<Language>::Iterator TranslationsModel::findLanguage(const QString& key) const
{
    return std::ranges::find_if(d->m_languages, [key](const Language& lang) { return lang.key == key; });
}

std::optional<Language> TranslationsModel::findLanguageAsOptional(const QString& key) const
{
    auto found = findLanguage(key);
    if (found != d->m_languages.end()) {
        return *found;
    }
    return {};
}

QString TranslationsModel::systemLanguage() const
{
    const QString code = bestMatch(systemWanted(), codesOf(d->m_languages), d->m_also);
    return code.isEmpty() ? QString(g_defaultLangCode) : code;
}

bool TranslationsModel::followsSystem() const
{
    return d->m_followSystem;
}

QVariantList TranslationsModel::languageList() const
{
    QVariantList list;
    for (const Language& l : d->m_languages)
        list.append(QVariantMap{ { "code", l.key },
                                 { "name", l.languageName() } });
    return list;
}

void TranslationsModel::setUseSystemLocale(const bool useSystemLocale) const
{
    APPLICATION->settings()->set("UseSystemLocale", useSystemLocale);
    QLocale::setDefault(useSystemLocale ? QLocale::system() : QLocale(selectedLanguage()));
}

bool TranslationsModel::selectLanguage(QString key) const
{
    d->m_followSystem = key.isEmpty();
    if (key.isEmpty())
        key = systemLanguage();
    auto langPtr = findLanguageAsOptional(key);
    if (!langPtr.has_value()) {
        qWarning() << "Asked for a language Portal does not know," << key << "- using the PC's language";
        d->m_followSystem = true;
        key = systemLanguage();
        langPtr = findLanguageAsOptional(key);
    }
    const QString& langCode = langPtr ? langPtr->key : QString(g_defaultLangCode);

    /*
     * FIXME: potential source of crashes:
     * In a multithreaded application, the default locale should be set at application startup, before any non-GUI threads are created.
     * This function is not reentrant.
     */
    const bool useSystemLocale = APPLICATION->settings()->get("UseSystemLocale").toBool();
    QLocale::setDefault(useSystemLocale ? QLocale::system() : QLocale(langCode));
    d->m_selectedLanguage = langCode;

    // Already in: the start put it there before the settings were read, or nothing changed.
    if (d->m_installed.code == langCode && !d->m_installed.translators.empty())
        return true;

    QElapsedTimer timer;
    timer.start();
    useFontsOf(langCode);
    d->m_installed.remove();
    bool successful = true;
    putBuiltIn(d->m_installed, langCode);
    if (langPtr && langPtr->localFile)
        successful = put(d->m_installed, std::make_unique<POTranslator>(FS::PathCombine(d->m_dir.path(), langCode + ".po")));
    d->m_installed.code = langCode;
    qInfo() << "Language:" << langCode << (d->m_followSystem ? "(this PC's)" : "(picked)") << "in" << timer.elapsed() << "ms";
    return successful;
}

QModelIndex TranslationsModel::selectedIndex() const
{
    auto found = findLanguage(d->m_selectedLanguage);
    if (found != d->m_languages.end()) {
        return index(std::distance(d->m_languages.begin(), found), 0, QModelIndex());
    }
    return {};
}

QString TranslationsModel::selectedLanguage() const
{
    return d->m_selectedLanguage;
}
