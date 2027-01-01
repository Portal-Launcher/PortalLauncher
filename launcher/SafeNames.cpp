// SPDX-License-Identifier: GPL-3.0-only
#include "SafeNames.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>
#include <filesystem>
#include <system_error>

namespace SafeNames {

namespace {

#ifdef Q_OS_WIN32
constexpr Qt::CaseSensitivity kCase = Qt::CaseInsensitive;
#else
constexpr Qt::CaseSensitivity kCase = Qt::CaseSensitive;
#endif

// Windows opens a device, not a file, for these, whatever ending they carry.
bool isDevice(const QString& name)
{
    static const QRegularExpression device(QStringLiteral("^(con|prn|aux|nul|conin\\$|conout\\$|(com|lpt)[0-9\\x{b9}\\x{b2}\\x{b3}])\\s*(\\..*)?$"),
                                           QRegularExpression::CaseInsensitiveOption);
    return device.match(name).hasMatch();
}

// The path with every link in it followed, as far as it exists.
QString resolved(const QString& path)
{
    std::error_code error;
    const std::filesystem::path real = std::filesystem::weakly_canonical(QDir::cleanPath(path).toStdU16String(), error);
    return error ? QString() : QDir::cleanPath(QDir::fromNativeSeparators(QString::fromStdU16String(real.u16string())));
}

bool startsInside(const QString& root, const QString& path)
{
    if (root.isEmpty() || path.isEmpty())
        return false;
    return path.compare(root, kCase) == 0 || path.startsWith(root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/'), kCase);
}

}  // namespace

bool isPlain(const QString& name)
{
    if (name.isEmpty() || name.size() > 255 || name == QLatin1String(".") || name == QLatin1String(".."))
        return false;
    for (const QChar c : name) {
        if (c.unicode() < 0x20 || c == QLatin1Char('/') || c == QLatin1Char('\\'))
            return false;
    }
#ifdef Q_OS_WIN32
    static const QString never = QStringLiteral("<>:\"|?*");
    for (const QChar c : name) {
        if (never.contains(c))
            return false;
    }
    // Windows drops these from the end, so the name would be another file's
    if (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' ')) || isDevice(name))
        return false;
#endif
    return true;
}

bool isPlainPath(const QString& path)
{
    const QStringList parts = path.split(QLatin1Char('/'));
    return std::all_of(parts.begin(), parts.end(), isPlain);
}

QString plain(const QString& name)
{
    // "!" too: Java reads what follows it in a path as a file inside a jar
    static const QString bad = QStringLiteral("<>:\"|?*!\\/");
    QString out = name;
    for (QChar& c : out) {
        // what does not print can make a name read as another ("gpj.exe" for "exe.jpg")
        if ((!c.isPrint() && !c.isSurrogate()) || bad.contains(c))
            c = QLatin1Char('-');
    }
    // Kept short enough for ".disabled" and a number in front, with its ending
    if (out.size() > 200) {
        const qsizetype dot = out.lastIndexOf(QLatin1Char('.'));
        const QString ending = dot > 0 && out.size() - dot <= 16 ? out.mid(dot) : QString();
        out = out.left(200 - ending.size()) + ending;
    }
    while (out.endsWith(QLatin1Char('.')) || out.endsWith(QLatin1Char(' ')))
        out.chop(1);
    if (out.isEmpty())
        return QStringLiteral("unnamed");
    if (isDevice(out))
        out.prepend(QLatin1Char('_'));
    return out;
}

std::optional<QString> inArchive(const QString& entry)
{
    const QStringList parts = entry.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QStringList out;
    for (const QString& part : parts) {
        if (part == QLatin1String(".."))
            return std::nullopt;
        if (part != QLatin1String("."))
            out.append(isPlain(part) ? part : plain(part));
    }
    if (out.isEmpty())
        return QString();
    return out.join(QLatin1Char('/')) + (entry.endsWith(QLatin1Char('/')) ? QStringLiteral("/") : QString());
}

bool isInside(const QString& root, const QString& path)
{
    if (root.isEmpty() || path.isEmpty() || QDir::isRelativePath(root) || QDir::isRelativePath(path))
        return false;
    return startsInside(resolved(root), resolved(path));
}

bool sameFolder(const QString& a, const QString& b)
{
    if (a.isEmpty() || b.isEmpty())
        return false;
    if (QDir::cleanPath(QDir::fromNativeSeparators(a)).compare(QDir::cleanPath(QDir::fromNativeSeparators(b)), kCase) == 0)
        return true;
    const QString left = resolved(a);
    return !left.isEmpty() && left.compare(resolved(b), kCase) == 0;
}

QStringList ownWorkFiles()
{
    return {
        QStringLiteral(".portal-updates"),        // updates under way, their undo and what the last look found
        QStringLiteral(".portal-hunt.json"),      // a search for a broken mod
        QStringLiteral("portal-pack-back.json"),  // the pack version to go back to
        QStringLiteral("shared-worlds"),          // worlds kept going with friends: they belong to this account and this PC
        QStringLiteral("portal-test.json"),       // which test version of a shared pack it is
        QStringLiteral("portal-help-undo.json"),  // what a friend's help changed, and what was there before
        QStringLiteral("portal-runs.json"),       // how the last games ran on this PC
        QStringLiteral("portal-frames.txt"),      // and the one before they were counted
        QStringLiteral("portal-crashes.json"),    // what crashed it on this PC, and what was tried
        QStringLiteral("portal-missing.json"),    // files it came back from its archive without, and where to look for them
        QStringLiteral("portal-move.json"),       // which version it was moved from, and which mods wait for one
        QStringLiteral("friend-world.json"),      // whose world it was made for, and which files came from there
    };
}

QStringList ownGameWorkFiles()
{
    return { QStringLiteral(".portal-swap") };  // files going in together, and the plan for them
}

namespace {

// By what the folder holds, not by asking for each: on a disk that tells case apart, ".Portal-Updates" is not ours, and
// on one that does not, it is.
bool removeFrom(const QString& folder, const QStringList& ours, QStringList* found)
{
    bool ok = true;
    for (const QFileInfo& entry : QDir(folder).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
        if (!ours.contains(entry.fileName(), kCase))
            continue;
        if (found)
            found->append(entry.fileName());
        // a link is taken out, never what it leads to
        const QString path = entry.absoluteFilePath();
        const bool link = entry.isSymLink() || entry.isJunction();
        const bool gone = !entry.isDir() ? QFile::remove(path) : link ? QDir().rmdir(path) || QFile::remove(path) : QDir(path).removeRecursively();
        ok = ok && gone;
    }
    return ok;
}

}  // namespace

bool removeOwnWorkFiles(const QString& instanceRoot, QStringList* found)
{
    bool ok = removeFrom(instanceRoot, ownWorkFiles() + ownGameWorkFiles(), found);
    for (const char* game : { "minecraft", ".minecraft" }) {
        if (const QFileInfo folder(QDir(instanceRoot).filePath(QLatin1String(game))); folder.isDir() && !folder.isSymLink() && !folder.isJunction())
            ok = removeFrom(folder.absoluteFilePath(), ownGameWorkFiles(), found) && ok;
    }
    return ok;
}

}  // namespace SafeNames
