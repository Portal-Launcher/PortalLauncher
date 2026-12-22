// SPDX-License-Identifier: GPL-3.0-only
#include "SkinFiles.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include "ui/shell/skin/SkinImage.h"
#include "SystemWords.h"

namespace Wardrobe {

namespace {

QString say(const char* text)
{
    return QCoreApplication::translate("Wardrobe", text);
}

constexpr int MaxNameLength = 64;

// Windows keeps these for devices, with or without an extension.
bool isReservedName(const QString& name)
{
    static const QSet<QString> reserved = [] {
        QSet<QString> set{ "con", "prn", "aux", "nul" };
        for (int i = 1; i <= 9; i++) {
            set.insert(QStringLiteral("com%1").arg(i));
            set.insert(QStringLiteral("lpt%1").arg(i));
        }
        return set;
    }();
    return reserved.contains(name.section(QLatin1Char('.'), 0, 0).trimmed().toLower());
}

}  // namespace

QString nameProblem(const QString& name)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return say(QT_TRANSLATE_NOOP("Wardrobe", "A skin needs a name."));
    if (trimmed.size() > MaxNameLength)
        return QCoreApplication::translate("Wardrobe", "That name is too long. Keep it under %1 letters.").arg(MaxNameLength + 1);
    static const QRegularExpression forbidden(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]"));
    if (forbidden.match(trimmed).hasMatch())
        return say(QT_TRANSLATE_NOOP("Wardrobe", "A name cannot have any of these in it: \\ / : * ? \" < > |"));
    if (trimmed.endsWith(QLatin1Char('.')))
        return say(QT_TRANSLATE_NOOP("Wardrobe", "A name cannot end with a dot."));
    if (isReservedName(trimmed))
        return OnWindows ? say(QT_TRANSLATE_NOOP("Wardrobe", "Windows keeps that name for itself. Pick another one."))
                         : say(QT_TRANSLATE_NOOP("Wardrobe", "That name does not work on Windows, where a friend may open it. Pick another one."));
    return {};
}

QString uniqueName(const QString& wanted, const std::function<bool(const QString&)>& taken)
{
    if (!taken(wanted))
        return wanted;
    // A name with a thousand twins is not a case worth more than a stop; the time makes it different.
    for (int n = 2; n < 1000; n++) {
        const QString candidate = QStringLiteral("%1 %2").arg(wanted).arg(n);
        if (!taken(candidate))
            return candidate;
    }
    return QStringLiteral("%1 %2").arg(wanted).arg(QDateTime::currentMSecsSinceEpoch());
}

QString prettyName(const QString& fileBase)
{
    QString text = fileBase;
    if (text.endsWith(QLatin1String(".png"), Qt::CaseInsensitive))
        text.chop(4);
    text.replace(QRegularExpression(QStringLiteral("[-_]+")), QStringLiteral(" "));
    // Whatever a file name may hold but a skin name may not.
    text.remove(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]")));
    text = text.simplified();
    while (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    text = text.trimmed();
    if (text.size() > MaxNameLength)
        text = text.left(MaxNameLength).trimmed();
    if (text.isEmpty() || isReservedName(text))
        return say(QT_TRANSLATE_NOOP("Wardrobe", "Skin"));
    text[0] = text.at(0).toUpper();
    return text;
}

QString nameFromUrl(const QUrl& url, const QString& fallback)
{
    QString last = url.path().section(QLatin1Char('/'), -1);
    last = QUrl::fromPercentEncoding(last.toUtf8());
    if (last.endsWith(QLatin1String(".png"), Qt::CaseInsensitive))
        last.chop(4);
    // A texture address ends in a hash, which says nothing to the person.
    static const QRegularExpression hash(QStringLiteral("^[0-9a-fA-F]{20,}$"));
    if (last.isEmpty() || hash.match(last).hasMatch() || last.toLower() == QLatin1String("skin"))
        return fallback;
    return prettyName(last);
}

bool isPlayerName(const QString& name)
{
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9_]{3,16}$"));
    return valid.match(name).hasMatch();
}

namespace {

Check fromVerdict(const SkinKit::Verdict& verdict, const QString& what)
{
    Check check;
    check.ok = verdict.ok;
    check.legacy = verdict.legacy;
    check.message = verdict.message;
    if (!verdict.ok && verdict.code == QLatin1String("format") && !what.isEmpty())
        check.message = QCoreApplication::translate("Wardrobe", "That %1 does not lead to a PNG image. Skins are PNG files.").arg(what);
    return check;
}

}  // namespace

Check checkFile(const QString& path)
{
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile() || !info.isReadable())
        return { false, false, say(QT_TRANSLATE_NOOP("Wardrobe", "That file could not be opened.")) };
    if (info.size() > MaxSkinBytes)
        return { false, false, say(QT_TRANSLATE_NOOP("Wardrobe", "That file is far bigger than a skin ever is. Skins are PNG files under 1 MB.")) };
    Check check = fromVerdict(SkinKit::inspect(path), QString());
    if (check.ok) {
        const QImage picture(path);
        if (!hasBody(picture))
            check = { false, check.legacy, bodyProblem(picture) };
    }
    return check;
}

Check checkData(const QByteArray& data, const QString& what)
{
    if (data.isEmpty())
        return { false, false, say(QT_TRANSLATE_NOOP("Wardrobe", "Nothing came back, so there is no skin to keep.")) };
    if (data.size() > MaxSkinBytes)
        return { false, false, say(QT_TRANSLATE_NOOP("Wardrobe", "That is far bigger than a skin ever is. Skins are PNG files under 1 MB.")) };
    SkinKit::Verdict verdict;
    QImage picture;
    picture.loadFromData(data, "PNG");
    SkinKit::decode(data, &verdict);
    Check check = fromVerdict(verdict, what);
    if (check.ok && !hasBody(picture))
        check = { false, check.legacy, bodyProblem(picture) };
    return check;
}

bool hasBody(const QImage& picture)
{
    if (picture.width() < 56 || picture.height() < 32)
        return false;
    const QImage argb = picture.convertToFormat(QImage::Format_ARGB32);
    // Legs, the lower body and arm ends: below where a cape (17 rows) or its wings (22) reach.
    for (int y = 22; y < 32; y++) {
        const QRgb* row = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        for (int x = 0; x < 56; x++) {
            if (qAlpha(row[x]) > 0)
                return true;
        }
    }
    return false;
}

QString bodyProblem(const QImage& picture)
{
    if (hasBody(picture))
        return {};
    if (picture.size() == QSize(64, 32))
        return say(QT_TRANSLATE_NOOP("Wardrobe", "That looks like a cape, not a skin: it has no body in it. Capes come with your account and are picked beside Cape."));
    return say(QT_TRANSLATE_NOOP("Wardrobe", "That picture has no body in it, so there is nothing for Minecraft to wear."));
}

}  // namespace Wardrobe
