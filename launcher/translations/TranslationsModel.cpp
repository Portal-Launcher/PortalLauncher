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
#include <QCryptographicHash>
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

#include "BuildConfig.h"
#include "FileSystem.h"
#include "Json.h"
#include "net/ChecksumValidator.h"
#include "net/NetJob.h"

#include "POTranslator.h"

#include "Application.h"
#include "settings/SettingsObject.h"

static constexpr QLatin1String g_defaultLangCode("en_US");

namespace {
enum class FileType : std::uint8_t { None, Qm, Po };

// A language with less of Portal than this is listed, with how much it has, but never picked for anybody by itself:
// a window that is half one language and half English reads worse than English alone.
constexpr double AutoPickPercent = 90.0;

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
        QString result;
        if (key == "es_UY") {
            result = u8"Español de Latinoamérica";
        } else if (key == "es_AR") {
            result = u8"Español de Argentina";
        } else if (key == "en_NZ") {
            result = u8"New Zealand English";  // No idea why qt translates this to just english and not to New Zealand English
        } else if (key == "en@pirate" || key == "en_US@pirate") {
            result = u8"Tongue of the High Seas";
        } else if (key == "en@uwu" || key == "en_US@uwu") {
            result = u8"Cute Engwish";
        } else if (key == "tok") {
            result = u8"toki pona";
        } else if (key == "uz") {
            result = u8"Özbekça";
        } else if (key == "zh_Hant_HK") {
            result = u8"繁體中文 (香港)";
        } else if (key == "nan") {
            result = u8"閩南語";  // Using traditional Chinese script. Not sure if we should use simplified instead?
        } else {
            result = locale.nativeLanguageName();
            // Two of a language's countries would read the same (Português, Português); Qt already tells some apart
            // itself (British English), and those keep their own name.
            const QString territory = locale.nativeTerritoryName();
            if (!territory.isEmpty() && key.contains('_') && !key.contains('@') &&
                result == QLocale(locale.language()).nativeLanguageName())
                result = QStringLiteral("%1 (%2)").arg(result, territory);
        }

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

    bool complete() const { return percentTranslated() >= AutoPickPercent; }

    QString key;
    QLocale locale;
    // from i18n/languages.json
    QString name;
    bool bundled = false;
    // how much of Portal it covers, from i18n/launcher/status.json
    unsigned translated = 0;
    unsigned total = 0;

    // a community language's file, from Prism's translations index
    QString fileName;
    std::size_t fileSize = 0;
    QString fileSha1;
    FileType localFileType = FileType::None;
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
    auto t = std::make_unique<QTranslator>();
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

// Every language Portal knows, from the two files built into it. Read in well under a millisecond.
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
        catalog.languages.append(lang);
    }
    if (std::ranges::none_of(catalog.languages, [](const Language& l) { return l.key == g_defaultLangCode; })) {
        Language english(g_defaultLangCode);
        english.bundled = true;
        catalog.languages.prepend(english);
    }
    return catalog;
}

QStringList autoPickable(const QList<Language>& languages)
{
    QStringList codes;
    for (const Language& l : languages)
        if (l.key == g_defaultLangCode || (l.bundled && l.complete()))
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
    QString code = bestMatch(systemWanted(), autoPickable(catalog.languages), catalog.also);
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

    Net::Request* m_indexTask = nullptr;
    bool m_indexLoaded = false;
    QString m_afterIndex;
    QString m_downloadingTranslation;
    NetJob::Ptr m_downloadJob;
    NetJob::Ptr m_indexJob;
    QString m_nextDownload;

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
    selectLanguage(saved);
    // A language that comes from Prism's translations is checked for a newer file once a start, in the background.
    if (auto lang = findLanguageAsOptional(d->m_selectedLanguage); lang && !lang->bundled)
        updateLanguage(lang->key);

    d->watcher = new QFileSystemWatcher(this);
    connect(d->watcher, &QFileSystemWatcher::directoryChanged, this, &TranslationsModel::translationDirChanged);
    if (FS::ensureFolderPathExists(path))
        d->watcher->addPath(d->m_dir.canonicalPath());
}

TranslationsModel::~TranslationsModel() = default;

void TranslationsModel::loadCatalog()
{
    Catalog catalog = readCatalog();
    // Portal's own languages first, then the rest; by name within each, the way they are written.
    std::ranges::stable_sort(catalog.languages, [](const Language& a, const Language& b) {
        if (a.bundled != b.bundled)
            return a.bundled;
        return QString::localeAwareCompare(a.languageName(), b.languageName()) < 0;
    });
    beginResetModel();
    d->m_languages = catalog.languages;
    d->m_also = catalog.also;
    endResetModel();
}

void TranslationsModel::translationDirChanged(const QString& path)
{
    qDebug() << "Translations folder changed:" << path;
    reloadLocalFiles();
    // a file for the language in use came in or changed: read it again
    if (auto lang = findLanguageAsOptional(d->m_selectedLanguage); lang && !lang->bundled) {
        d->m_installed.code.clear();
        selectLanguage(d->m_followSystem ? QString() : d->m_selectedLanguage);
    }
}

void TranslationsModel::indexReceived()
{
    qDebug() << "Got the translations index";
    d->m_indexJob.reset();
    d->m_indexLoaded = true;
    reloadLocalFiles();
    if (!d->m_afterIndex.isEmpty()) {
        const QString key = std::exchange(d->m_afterIndex, QString());
        downloadTranslation(key);
    }
}

namespace {
// Prism's index: which file each language is in, its size and checksum.
void readIndex(const QString& path, QList<Language>& languages)
{
    auto parse = [&languages, &path] -> Result<> {
        TRY_INTO(const auto& doc, Json::requireObject(path))

        TRY_INTO(const auto& fileType, Json::requireString(doc, "file_type"))
        if (fileType != "MMC-TRANSLATION-INDEX") {
            return std::unexpected("index file is of unknown file type " + fileType);
        }
        TRY_INTO(const auto& version, Json::requireInteger(doc, "version"))
        if (version > 2) {
            return std::unexpected(QString("index file is of unknown format version %1").arg(version));
        }
        TRY_INTO(const auto& langObjs, Json::requireObject(doc, "languages"))
        for (auto iter = langObjs.begin(); iter != langObjs.end(); ++iter) {
            auto found = std::ranges::find_if(languages, [&](const Language& l) { return l.key == iter.key(); });
            // Portal's own languages are built in: Prism's file for one of them would only be older words.
            if (found == languages.end() || found->bundled)
                continue;
            TRY_INTO(const auto& langObj, Json::requireObject(iter.value()))
            TRY_INTO(found->fileName, Json::requireString(langObj, "file"))
            TRY_INTO(found->fileSha1, Json::requireString(langObj, "sha1"))
            TRY_INTO(found->fileSize, Json::requireInteger(langObj, "size"))
        }
        return {};
    };
    if (auto res = parse(); !res) {
        qCritical() << "The translations index could not be read:" << res.error();
    }
}
}  // namespace

void TranslationsModel::reloadLocalFiles()
{
    const auto indexPath = d->m_dir.absoluteFilePath("index_v2.json");
    if (QFileInfo::exists(indexPath))
        readIndex(indexPath, d->m_languages);

    for (Language& l : d->m_languages)
        if (!l.bundled)
            l.localFileType = FileType::None;
    const auto entries = d->m_dir.entryInfoList({ "mmc_*.qm", "*.po" }, QDir::Files | QDir::NoDotAndDotDot);
    for (const auto& entry : entries) {
        QString langCode;
        FileType fileType = FileType::None;
        if (entry.completeSuffix() == "qm") {
            langCode = entry.baseName().remove(0, 4);
            fileType = FileType::Qm;
        } else if (entry.completeSuffix() == "po") {
            langCode = entry.baseName();
            fileType = FileType::Po;
        } else {
            continue;
        }
        auto found = findLanguage(langCode);
        if (found != d->m_languages.end()) {
            // A .po beside the launcher is somebody working on a translation: it wins over what is built in.
            if (!found->bundled || fileType == FileType::Po)
                found->localFileType = std::max(fileType, found->localFileType);
        } else if (fileType == FileType::Po) {
            Language local(langCode);
            local.localFileType = FileType::Po;
            beginInsertRows({}, d->m_languages.size(), d->m_languages.size());
            d->m_languages.append(local);
            endInsertRows();
        }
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
    const QString code = bestMatch(systemWanted(), autoPickable(d->m_languages), d->m_also);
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
                                 { "name", l.languageName() },
                                 { "percent", qRound(l.percentTranslated()) },
                                 { "complete", l.bundled && l.complete() } });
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
    if (langPtr && langPtr->bundled && langPtr->localFileType != FileType::Po) {
        putBuiltIn(d->m_installed, langCode);
    } else {
        // English under it, Qt's words if this Qt has them, then the language's own file from Prism's translations.
        putBuiltIn(d->m_installed, g_defaultLangCode);
        for (const QString& module : QtModules)
            put(d->m_installed, loaded(QLibraryInfo::path(QLibraryInfo::TranslationsPath) + QStringLiteral("/%1_%2.qm").arg(module, langCode)));
        successful = false;
        if (langPtr && langPtr->localFileType == FileType::Po) {
            successful = put(d->m_installed, std::make_unique<POTranslator>(FS::PathCombine(d->m_dir.path(), langCode + ".po")));
        } else if (langPtr && langPtr->localFileType == FileType::Qm) {
            auto t = std::make_unique<QTranslator>();
            if (t->load("mmc_" + langCode, d->m_dir.path()))
                successful = put(d->m_installed, std::move(t));
        }
    }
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

void TranslationsModel::downloadIndex()
{
    if (d->m_indexJob || d->m_downloadJob) {
        return;
    }
    qDebug() << "Downloading the translations index";
    d->m_indexJob.reset(new NetJob("Translations Index", APPLICATION->network()));
    const MetaEntryPtr entry = APPLICATION->metacache()->resolveEntry("translations", "index_v2.json");
    entry->setStale(true);
    auto task = Net::Request::makeCached(QUrl(BuildConfig.TRANSLATION_FILES_URL + "index_v2.json"), entry);
    d->m_indexTask = task.get();
    d->m_indexJob->addNetAction(task);
    d->m_indexJob->setAskRetry(false);
    connect(d->m_indexJob.get(), &NetJob::failed, this, &TranslationsModel::indexFailed);
    connect(d->m_indexJob.get(), &NetJob::succeeded, this, &TranslationsModel::indexReceived);
    d->m_indexJob->start();
}

void TranslationsModel::updateLanguage(const QString& key)
{
    auto found = findLanguageAsOptional(key);
    // Portal's own languages are in the launcher already: nothing to fetch, and nothing to ask the network.
    if (!found.has_value() || found->bundled) {
        return;
    }
    if (!d->m_indexLoaded) {
        d->m_afterIndex = key;
        downloadIndex();
        return;
    }
    downloadTranslation(key);
}

void TranslationsModel::downloadTranslation(const QString& key)
{
    if (d->m_downloadJob) {
        d->m_nextDownload = key;
        return;
    }
    auto lang = findLanguageAsOptional(key);
    if (!lang.has_value() || lang->fileName.isEmpty()) {
        qWarning() << "Prism's translations have no file for" << key;
        return;
    }

    d->m_downloadingTranslation = key;
    const MetaEntryPtr entry = APPLICATION->metacache()->resolveEntry("translations", "mmc_" + key + ".qm");
    entry->setStale(true);

    auto dl = Net::Request::makeCached(QUrl(BuildConfig.TRANSLATION_FILES_URL + lang->fileName), entry);
    dl->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha1, lang->fileSha1));
    dl->setProgress(dl->getProgress(), lang->fileSize);

    d->m_downloadJob.reset(new NetJob("Translation for " + key, APPLICATION->network()));
    d->m_downloadJob->addNetAction(dl);
    d->m_downloadJob->setAskRetry(false);

    connect(d->m_downloadJob.get(), &NetJob::succeeded, this, &TranslationsModel::dlGood);
    connect(d->m_downloadJob.get(), &NetJob::failed, this, &TranslationsModel::dlFailed);

    d->m_downloadJob->start();
}

void TranslationsModel::downloadNext()
{
    if (!d->m_nextDownload.isEmpty()) {
        downloadTranslation(d->m_nextDownload);
        d->m_nextDownload.clear();
    }
}

void TranslationsModel::dlFailed(const QString& reason)
{
    qCritical() << "Translations Download Failed:" << reason;
    d->m_downloadJob.reset();
    downloadNext();
}

void TranslationsModel::dlGood()
{
    qDebug() << "Got translation:" << d->m_downloadingTranslation;
    reloadLocalFiles();
    if (d->m_downloadingTranslation == d->m_selectedLanguage) {
        d->m_installed.code.clear();
        selectLanguage(d->m_followSystem ? QString() : d->m_selectedLanguage);
    }
    d->m_downloadJob.reset();
    downloadNext();
}

void TranslationsModel::indexFailed(const QString& reason) const
{
    qCritical() << "Translations Index Download Failed:" << reason;
    d->m_indexJob.reset();
}
