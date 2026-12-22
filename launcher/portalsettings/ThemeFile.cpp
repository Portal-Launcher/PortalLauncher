// SPDX-License-Identifier: GPL-3.0-only
#include "ThemeFile.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QStringList>
#include <cmath>
#include <utility>

#include "AppearanceValues.h"
#include "FileSystem.h"

namespace PortalSettings {

namespace {

QString words(const char* text)
{
    return QCoreApplication::translate("PortalSettings::ThemeFile", text);
}

ThemeRead refused(const QString& problem)
{
    ThemeRead out;
    out.problem = problem;
    return out;
}

// "#rrggbb" and nothing else: no names, no alpha, no three-digit short form.
bool readColor(const QJsonValue& value, QColor* color)
{
    static const QRegularExpression hex(QStringLiteral("\\A#[0-9a-fA-F]{6}\\z"));
    if (!value.isString() || !hex.match(value.toString()).hasMatch())
        return false;
    *color = QColor::fromString(value.toString());
    return color->isValid();
}

// Text a person typed as a name. Spaces and line ends are tidied into single spaces; anything
// else that cannot be shown (a control character, a mark that turns the text around) turns the
// name down instead of being quietly taken out, because what is left may read as something else.
bool readName(const QJsonValue& value, QString* name)
{
    if (!value.isString() || value.toString().size() > 4 * kThemeNameMax)
        return false;
    const QString tidy = value.toString().simplified();
    *name = cleanThemeName(tidy);
    return *name == tidy;
}

// JSON as text, in UTF-8 that is whole. Nothing else gets as far as the parser.
bool readObject(const QByteArray& bytes, QJsonObject* object)
{
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString text = utf8.decode(bytes);
    if (utf8.hasError() || text.contains(QChar(0)) || text.contains(QChar(QChar::ReplacementCharacter)))
        return false;
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return false;
    *object = document.object();
    return true;
}

}  // namespace

QString cleanThemeName(const QString& name)
{
    QString out;
    // By whole characters: half of a pair is not a letter, and an emoji is a pair.
    const QList<uint> points = name.toUcs4();
    for (const uint c : points) {
        // Control characters and the marks that turn the direction of text around are not printable.
        if (QChar::isPrint(c)) {
            if (QChar::requiresSurrogates(c)) {
                out.append(QChar(QChar::highSurrogate(c)));
                out.append(QChar(QChar::lowSurrogate(c)));
            } else {
                out.append(QChar(char16_t(c)));
            }
        } else if (QChar::isSpace(c)) {
            out.append(QLatin1Char(' '));
        }
    }
    out = out.simplified().left(kThemeNameMax);
    if (!out.isEmpty() && out.back().isHighSurrogate())
        out.chop(1);
    return out.trimmed();
}

QString themeFileName(const QString& name)
{
    QString base = FS::RemoveInvalidFilenameChars(cleanThemeName(name), QLatin1Char('-')).trimmed();
    while (base.endsWith(QLatin1Char('.')))
        base.chop(1);
    if (base.isEmpty())
        base = QStringLiteral("My look");
    return base + kThemeFileEnding;
}

QByteArray writeTheme(const SharedTheme& theme)
{
    QJsonObject object{ { QStringLiteral("format"), QStringLiteral("portal-theme") },
                        { QStringLiteral("version"), 1 },
                        { QStringLiteral("name"), cleanThemeName(theme.name) },
                        { QStringLiteral("look"), cleanTheme(theme.theme) },
                        { QStringLiteral("accent"), cleanAccent(theme.accent.name()).name() } };
    if (!cleanThemeName(theme.author).isEmpty())
        object.insert(QStringLiteral("author"), cleanThemeName(theme.author));
    if (theme.scale > 0)
        object.insert(QStringLiteral("size"), cleanScale(theme.scale));
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

ThemeRead parseTheme(const QByteArray& bytes)
{
    if (bytes.size() > kThemeFileMaxBytes)
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This file is too big to be a theme.")));
    QJsonObject object;
    if (!readObject(bytes, &object) || object.value(QLatin1String("format")) != QJsonValue(QStringLiteral("portal-theme")))
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This is not a Portal theme file.")));
    // Whole numbers only: 1.0 is a number in JSON too, 1.5 is not a version.
    const QJsonValue version = object.value(QLatin1String("version"));
    if (!version.isDouble() || version.toDouble() != std::floor(version.toDouble()) || version.toDouble() < 1)
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This is not a Portal theme file.")));
    if (version.toDouble() > 1)
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This theme was made with a newer Portal. Update Portal to use it.")));

    static const QStringList known{ QStringLiteral("format"), QStringLiteral("version"), QStringLiteral("name"), QStringLiteral("author"),
                                    QStringLiteral("look"),   QStringLiteral("accent"),  QStringLiteral("size") };
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (!known.contains(it.key()))
            return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This theme holds something Portal does not know, so none of it is used.")));
    }

    ThemeRead out;
    if (!readName(object.value(QLatin1String("name")), &out.theme.name) || out.theme.name.isEmpty() ||
        out.theme.name.size() > kThemeNameMax)
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This theme has no name that can be shown.")));
    if (object.contains(QLatin1String("author")) &&
        (!readName(object.value(QLatin1String("author")), &out.theme.author) || out.theme.author.size() > kThemeNameMax))
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This theme names its maker in a way that cannot be shown.")));
    const QJsonValue look = object.value(QLatin1String("look"));
    if (!look.isString() || cleanTheme(look.toString()) != look.toString())
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This theme asks for a look Portal does not have.")));
    out.theme.theme = look.toString();
    if (!readColor(object.value(QLatin1String("accent")), &out.theme.accent))
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "The accent color of this theme is not a color.")));
    if (object.contains(QLatin1String("size"))) {
        const QJsonValue size = object.value(QLatin1String("size"));
        const int percent = size.toInt(-1);
        if (!size.isDouble() || size.toDouble() != percent || cleanScale(percent) != percent)
            return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "The interface size of this theme is not one Portal offers.")));
        out.theme.scale = percent;
    }
    out.ok = true;
    return out;
}

ThemeRead parseClassicTheme(const QByteArray& bytes)
{
    // These carry a whole palette, so they are longer than ours; still short.
    if (bytes.size() > 4 * kThemeFileMaxBytes)
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This file is too big to be a theme.")));
    QJsonObject object;
    if (!readObject(bytes, &object) || !object.value(QLatin1String("colors")).isObject())
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This is not a theme file.")));
    const QJsonObject colors = object.value(QLatin1String("colors")).toObject();
    ThemeRead out;
    QColor window;
    if (!readColor(colors.value(QLatin1String("Highlight")), &out.theme.accent) ||
        !readColor(colors.value(QLatin1String("Window")), &window))
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This theme has no colors Portal can use.")));
    out.theme.theme = window.lightnessF() > 0.5 ? QStringLiteral("light") : QStringLiteral("dark");
    out.theme.name = cleanThemeName(object.value(QLatin1String("name")).toString());
    if (out.theme.name.isEmpty())
        out.theme.name = words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "Classic theme"));
    out.ok = true;
    return out;
}

ThemeRead readThemeAt(const QString& path)
{
    QFileInfo picked(path);
    QString file = picked.absoluteFilePath();
    if (picked.isDir()) {
        const QDir folder(picked.absoluteFilePath());
        QString inside = folder.canonicalPath();
        if (inside.isEmpty())
            return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This folder cannot be opened.")));
        if (!inside.endsWith(QLatin1Char('/')))
            inside.append(QLatin1Char('/'));
        QStringList found;
        const QStringList entries = folder.entryList(QDir::Files | QDir::Hidden | QDir::System, QDir::Name);
        for (const QString& name : entries) {
            const bool ours = name.endsWith(kThemeFileEnding, Qt::CaseInsensitive);
            if (!ours && name.compare(QLatin1String("theme.json"), Qt::CaseInsensitive) != 0)
                continue;
            // A link may point anywhere on the disk; a theme folder has no say about files outside itself.
            const QFileInfo entry(folder.filePath(name));
            if (entry.isSymLink() || entry.isShortcut() || entry.isJunction() || !entry.canonicalFilePath().startsWith(inside))
                continue;
            found.append(name);
        }
        // Ours first: a folder made for both launchers has both.
        QStringList ours;
        for (const QString& name : std::as_const(found)) {
            if (name.endsWith(kThemeFileEnding, Qt::CaseInsensitive))
                ours.append(name);
        }
        if (ours.size() > 1)
            return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This folder holds more than one theme. Choose the file you want.")));
        if (found.isEmpty())
            return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "There is no theme in this folder.")));
        file = folder.filePath(ours.isEmpty() ? found.first() : ours.first());
    }

    const QFileInfo info(file);
    if (!info.isFile())
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This file cannot be opened.")));
    const bool classic = !info.fileName().endsWith(kThemeFileEnding, Qt::CaseInsensitive) &&
                         info.suffix().compare(QLatin1String("json"), Qt::CaseInsensitive) == 0;
    const qint64 most = classic ? 4 * kThemeFileMaxBytes : kThemeFileMaxBytes;
    QFile source(file);
    // The size is asked before a byte is read, and no more than that is ever read.
    if (info.size() > most)
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This file is too big to be a theme.")));
    if (!source.open(QIODevice::ReadOnly))
        return refused(words(QT_TRANSLATE_NOOP("PortalSettings::ThemeFile", "This file cannot be opened.")));
    const QByteArray bytes = source.read(most + 1);
    if (classic) {
        // A theme of ours saved as .json reads as ours.
        const ThemeRead own = parseTheme(bytes);
        return own.ok ? own : parseClassicTheme(bytes);
    }
    return parseTheme(bytes);
}

}  // namespace PortalSettings
