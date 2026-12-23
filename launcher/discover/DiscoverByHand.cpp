// SPDX-License-Identifier: GPL-3.0-only
#include "DiscoverByHand.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <utility>

#include "SafeNames.h"

namespace Discovery {

namespace {

QString fileHash(const QString& path, const QString& type)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(type == QLatin1String("sha512") ? QCryptographicHash::Sha512 : type == QLatin1String("md5") ? QCryptographicHash::Md5 : QCryptographicHash::Sha1);
    if (!hash.addData(&file))
        return {};
    return QString::fromLatin1(hash.result().toHex());
}

// The name without what a browser changes in it: the number of a second copy, and the signs it swaps.
QString plainName(const QString& name)
{
    static const QRegularExpression copy(QStringLiteral("\\s*\\(\\d+\\)(?=\\.[^.]+$)"));
    static const QRegularExpression signs(QStringLiteral("[-+._]"));
    QString plain = name.toLower();
    plain.remove(copy);
    plain.replace(signs, QStringLiteral(" "));
    return plain.simplified();
}

// Whether the file is worth reading, or, without a hash, is the one.
bool mightBe(const HandFile& file, const QString& plain, const QFileInfo& info)
{
    const bool named = info.fileName().compare(file.name, Qt::CaseInsensitive) == 0;
    if (file.hash.isEmpty())
        return named && (file.size <= 0 || file.size == info.size());
    return named || (file.size > 0 ? file.size == info.size() : plainName(info.fileName()) == plain);
}

}  // namespace

HandLook findByHand(const QList<HandFile>& wanted, const QList<HandFolder>& folders, const QStringList& inUse, QHash<QString, HandSum> sums)
{
    HandLook look;
    look.sums = std::move(sums);
    QStringList plain;
    for (const HandFile& file : wanted)
        plain.append(plainName(file.name));
    QSet<QString> done;
    QSet<QString> walked;
    for (const HandFolder& folder : folders) {
        const QString real = folder.path.isEmpty() ? QString() : QFileInfo(folder.path).canonicalFilePath();
        if (real.isEmpty() || walked.contains(real))
            continue;
        walked.insert(real);
        QDirIterator files(folder.path, QDir::Files, folder.deep ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
        while (files.hasNext() && done.size() < wanted.size()) {
            files.next();
            const QFileInfo info = files.fileInfo();
            // A browser can make the file before there is anything in it.
            if (info.size() <= 0)
                continue;
            for (int i = 0; i < wanted.size(); i++) {
                const HandFile& file = wanted.at(i);
                if (done.contains(file.id) || !mightBe(file, plain.at(i), info))
                    continue;
                const QString path = info.absoluteFilePath();
                if (!file.hash.isEmpty()) {
                    const QString key = file.hashType + QLatin1Char('|') + path;
                    const qint64 modified = info.lastModified().toMSecsSinceEpoch();
                    HandSum sum = look.sums.value(key);
                    // One that is still being written is looked at again once there is more of it.
                    if (sum.hash.isEmpty() || sum.size != info.size() || sum.modified != modified) {
                        sum = { info.size(), modified, fileHash(path, file.hashType) };
                        look.sums.insert(key, sum);
                    }
                    if (sum.hash.compare(file.hash, Qt::CaseInsensitive) != 0)
                        continue;
                }
                done.insert(file.id);
                const bool used = std::any_of(inUse.cbegin(), inUse.cend(), [&path](const QString& root) { return SafeNames::isInside(QFileInfo(root).absoluteFilePath(), path); });
                look.found.append({ file.id, path, folder.keep || used });
            }
        }
    }
    return look;
}

}  // namespace Discovery
