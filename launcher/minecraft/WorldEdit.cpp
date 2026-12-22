// SPDX-License-Identifier: GPL-3.0-only
#include "WorldEdit.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QStorageInfo>
#include <QUuid>

#include <io/stream_reader.h>
#include <io/stream_writer.h>
#include <tag_compound.h>
#include <tag_primitive.h>
#include <tag_string.h>
#include <sstream>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <unistd.h>
#endif

#include "FileSystem.h"
#include "GZip.h"
#include "KeptFile.h"
#include "NbtText.h"

namespace WorldEdit {

namespace {

const QString kWorkPrefix = QStringLiteral(".portal-copy-");
constexpr int kPicture = 64;

}  // namespace

bool inUse(const QString& worldDir)
{
    const QString path = QDir(worldDir).filePath(QStringLiteral("session.lock"));
    const QFileInfo info(path);
    if (!info.exists() || info.size() == 0)
        return false;
    QFile file(path);
#ifdef Q_OS_UNIX
    if (!file.open(QIODevice::ReadWrite))
        return false;
    struct flock lock = {};
    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    return fcntl(file.handle(), F_GETLK, &lock) == 0 && lock.l_type != F_UNLCK;
#else
    // Windows keeps others from reading what somebody locked.
    return !file.open(QIODevice::ReadOnly) || file.read(1).isEmpty();
#endif
}

Before::Before(const QString& worldDir) : m_world(worldDir), m_look(look(worldDir)) {}

Before::Look Before::look(const QString& worldDir)
{
    const QFileInfo level(QDir(worldDir).filePath(QStringLiteral("level.dat")));
    // The game writes this one the moment it opens the world.
    const QFileInfo lock(QDir(worldDir).filePath(QStringLiteral("session.lock")));
    return { level.lastModified(), level.size(), lock.lastModified() };
}

bool Before::touched() const
{
    return inUse(m_world) || look(m_world) != m_look;
}

bool linked(const QString& worldDir)
{
    QDirIterator it(worldDir, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        if (it.fileInfo().isSymbolicLink() || it.fileInfo().isJunction())
            return true;
    }
    return false;
}

QString setName(const QString& worldDir, const QString& name)
{
    const QString path = QDir(worldDir).filePath(QStringLiteral("level.dat"));
    KeptFile::State state = KeptFile::State::NotRead;
    const auto packed = KeptFile::bytesOf(path, &state);
    if (!packed)
        return QObject::tr("Its level.dat cannot be read right now.");
    QByteArray plain;
    if (!GZip::unzip(*packed, plain))
        return QObject::tr("Its level.dat is damaged.");
    try {
        std::istringstream in(plain.toStdString());
        auto level = nbt::io::read_compound(in);
        if (!level.second || !level.second->has_key("Data", nbt::tag_type::Compound))
            return QObject::tr("Its level.dat is damaged.");
        level.second->at("Data").as<nbt::tag_compound>().put("LevelName", NbtText::write(name));
        std::ostringstream out;
        nbt::io::write_tag(level.first, *level.second, out);
        const std::string bytes = out.str();
        QByteArray repacked;
        if (!GZip::zip(QByteArray(bytes.data(), static_cast<qsizetype>(bytes.size())), repacked))
            return QObject::tr("Its level.dat could not be written.");
        return KeptFile::save(path, repacked);
    } catch (const std::exception&) {
        return QObject::tr("Its level.dat is damaged.");
    }
}

void clearUnfinished(const QString& savesDir)
{
    const QDir dir(savesDir);
    for (const QFileInfo& left : dir.entryInfoList({ kWorkPrefix + QLatin1Char('*') }, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot)) {
        // Another Portal may be copying this minute.
        if (left.lastModified().secsTo(QDateTime::currentDateTime()) > 24 * 60 * 60)
            FS::deletePath(left.absoluteFilePath());
    }
}

QString duplicate(const QString& savesDir, const QString& folder, const QString& name, QString* made)
{
    const QDir saves(savesDir);
    const QString from = saves.filePath(folder);
    if (!QFileInfo::exists(QDir(from).filePath(QStringLiteral("level.dat"))))
        return QObject::tr("The world is not there any more.");
    if (linked(from))
        return QObject::tr("Part of it is a link to another folder, and both worlds would share that part.");
    const Before before(from);
    qint64 needs = 0;
    QDirIterator it(from, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        needs += it.fileInfo().size();
    }
    // The drive keeps some room for the game as well.
    constexpr qint64 spare = 512ll * 1024 * 1024;
    const QStorageInfo drive(savesDir);
    if (drive.isValid() && drive.bytesAvailable() >= 0 && drive.bytesAvailable() < needs + spare)
        return QObject::tr("There is not enough room on the drive for a second one.");

    // One level down: the game lists every folder in here that has a level.dat, whatever it is called.
    const QString outer = saves.filePath(kWorkPrefix + QUuid::createUuid().toString(QUuid::Id128));
    const QString work = QDir(outer).filePath(QStringLiteral("world"));
    FS::copy copier(from, work);
    copier.copyDirectories(true).matcher(Filters::equals("session.lock"));
    QString why;
    if (!copier())
        why = QObject::tr("The world could not be copied completely, so nothing was added.");
    if (why.isEmpty() && before.touched())
        why = QObject::tr("Minecraft opened the world while it was being copied. Close the game and try again.");
    if (why.isEmpty())
        why = setName(work, name);
    if (why.isEmpty()) {
        const QString target = FS::DirNameFromString(name, { savesDir });
        if (target.isEmpty() || !QDir().rename(work, saves.filePath(target)))
            why = QObject::tr("The copy could not be put with the other worlds.");
        else if (made)
            *made = target;
    }
    FS::deletePath(outer);
    return why;
}

QString setPicture(const QString& worldDir, const QImage& picture, QByteArray* before)
{
    if (picture.isNull())
        return QObject::tr("The picture cannot be read.");
    const QString path = QDir(worldDir).filePath(QStringLiteral("icon.png"));
    QByteArray had;
    if (QFileInfo::exists(path)) {
        KeptFile::State state = KeptFile::State::NotRead;
        const auto bytes = KeptFile::bytesOf(path, &state);
        if (!bytes)
            return QObject::tr("The picture it has now cannot be read, so it was left alone.");
        had = *bytes;
    }
    const int side = std::min(picture.width(), picture.height());
    const QImage square = picture.copy((picture.width() - side) / 2, (picture.height() - side) / 2, side, side)
                              .scaled(kPicture, kPicture, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_RGBA8888);
    QByteArray png;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::WriteOnly) || !square.save(&buffer, "PNG"))
        return QObject::tr("The picture could not be made.");
    const QString why = KeptFile::save(path, png);
    if (why.isEmpty() && before)
        *before = had;
    return why;
}

QString putPictureBack(const QString& worldDir, const QByteArray& before)
{
    const QString path = QDir(worldDir).filePath(QStringLiteral("icon.png"));
    if (!before.isEmpty())
        return KeptFile::save(path, before);
    return !QFileInfo::exists(path) || QFile::remove(path) ? QString() : QObject::tr("The picture could not be taken away.");
}

}  // namespace WorldEdit
