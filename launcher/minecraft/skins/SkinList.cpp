// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2023 Trial97 <alexandru.tripon97@gmail.com>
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
 */

#include "SkinList.h"

#include <QDebug>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMimeData>
#include <QSet>

#include <algorithm>
#include <optional>

#include "FileSystem.h"
#include "minecraft/skins/SkinModel.h"
#include "ui/shell/skin/SkinImage.h"

SkinList::SkinList(QObject* parent, QString path, MinecraftAccountPtr acct) : QAbstractListModel(parent), m_acct(acct)
{
    FS::ensureFolderPathExists(m_dir.absolutePath());
    m_dir.setFilter(QDir::Readable | QDir::NoDotAndDotDot | QDir::Files | QDir::Dirs);
    m_dir.setSorting(QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
    m_watcher.reset(new QFileSystemWatcher(this));
    m_isWatching = false;
    connect(m_watcher.get(), &QFileSystemWatcher::directoryChanged, this, &SkinList::directoryChanged);
    connect(m_watcher.get(), &QFileSystemWatcher::fileChanged, this, &SkinList::fileChanged);
    m_indexTimer.setSingleShot(true);
    connect(&m_indexTimer, &QTimer::timeout, this, &SkinList::writeIndex);
    directoryChanged(path);
}

SkinList::~SkinList()
{
    // Nobody is to look at a list that is going.
    blockSignals(true);
    // An index that was never read and has nothing to add is left as it is.
    if (!m_unread || m_dirty) {
        save();
    }
}

void SkinList::startWatching()
{
    if (m_isWatching) {
        return;
    }
    update();
    m_isWatching = m_watcher->addPath(m_dir.absolutePath());
    if (m_isWatching) {
        qDebug() << "Started watching" << m_dir.absolutePath();
    } else {
        qDebug() << "Failed to start watching" << m_dir.absolutePath();
    }
}

void SkinList::stopWatching()
{
    save();
    if (!m_isWatching) {
        return;
    }
    m_isWatching = !m_watcher->removePath(m_dir.absolutePath());
    if (!m_isWatching) {
        qDebug() << "Stopped watching" << m_dir.absolutePath();
    } else {
        qDebug() << "Failed to stop watching" << m_dir.absolutePath();
    }
}

namespace {

void setUp(QDir& dir)
{
    dir.setFilter(QDir::Readable | QDir::NoDotAndDotDot | QDir::Files | QDir::Dirs);
    dir.setSorting(QDir::Name | QDir::IgnoreCase | QDir::LocaleAware);
}

QString indexIn(const QDir& dir)
{
    return dir.absoluteFilePath("index.json");
}

QString pictureIn(const QDir& dir, const QJsonObject& entry)
{
    return dir.absoluteFilePath(entry["name"].toString()) + ".png";
}

}  // namespace

SkinList::SkinList(QObject* parent, MinecraftAccountPtr acct, Deferred) : QAbstractListModel(parent), m_acct(acct)
{
    setUp(m_dir);
    m_watcher.reset(new QFileSystemWatcher(this));
    m_isWatching = false;
    m_adopted = false;
    connect(m_watcher.get(), &QFileSystemWatcher::directoryChanged, this, &SkinList::directoryChanged);
    connect(m_watcher.get(), &QFileSystemWatcher::fileChanged, this, &SkinList::fileChanged);
    m_indexTimer.setSingleShot(true);
    connect(&m_indexTimer, &QTimer::timeout, this, &SkinList::writeIndex);
}

SkinList::AccountSkin SkinList::accountSkinOf(const MinecraftAccountPtr& acct)
{
    const auto& profile = acct->accountData()->minecraftProfile;
    return { acct->profileName(), profile.skin.url, profile.skin.data, profile.skin.variant, profile.currentCape };
}

SkinList::Listing SkinList::readFolder(const QString& path, const AccountSkin& account, const QList<SkinModel>& before, bool behind)
{
    Listing out;
    QList<SkinModel>& newSkins = out.skins;
    QDir dir(path);
    setUp(dir);

    // Opening a picture and drawing its preview is what takes long, so one that is as it was comes from last time.
    const QFileInfoList folderContents = dir.entryInfoList();
    QHash<QString, QFileInfo> files;
    for (const QFileInfo& entry : folderContents) {
        files.insert(entry.fileName(), entry);
    }
    QHash<QString, SkinModel> unchanged;
    for (const SkinModel& skin : before) {
        const QString name = skin.name() + ".png";
        const auto file = files.constFind(name);
        if (file != files.constEnd() && skin.isStill(*file)) {
            unchanged.insert(name, skin);
        }
    }

    // With the skins of last time at hand there is no need to wait for whoever has the index open.
    std::optional<QByteArray> index;
    if (behind) {
        out.index = KeptFile::State::Unreadable;
    } else {
        index = KeptFile::bytesOf(indexIn(dir), &out.index, before.isEmpty() ? 5 : 1);
    }
    const QJsonDocument doc = index ? QJsonDocument::fromJson(*index) : QJsonDocument();
    out.damaged = index && !doc.isObject();
    if (doc.isObject()) {
        const QJsonArray entries = doc.object().value("skins").toArray();
        for (const QJsonValue& value : entries) {
            const QJsonObject entry = value.toObject();
            SkinModel s;
            if (const auto same = unchanged.constFind(entry["name"].toString() + ".png"); same != unchanged.constEnd()) {
                s = *same;
                s.setDetails(entry);
            } else {
                s = SkinModel(dir, entry);
            }
            if (s.isValid()) {
                newSkins << s;
            } else if (QFileInfo::exists(pictureIn(dir, entry))) {
                out.unopened << entry;
            }
        }
    } else {
        for (const SkinModel& skin : before) {
            const QString name = skin.name() + ".png";
            const auto same = unchanged.constFind(name);
            if (same != unchanged.constEnd()) {
                newSkins << *same;
            } else if (files.contains(name)) {
                SkinModel s(dir, skin.toJSON());
                if (s.isValid()) {
                    newSkins << s;
                } else {
                    out.unopened << skin.toJSON();
                }
            }
        }
    }
    // Nothing is known about the skins until the index can be read, so nothing is added on the strength of that.
    const bool unknown = out.index == KeptFile::State::Unreadable && before.isEmpty();

    bool needsSave = false;
    if (!account.url.isEmpty() && !account.data.isEmpty()) {
        const QImage worn = SkinKit::decode(account.data);
        QImage skinTexture;
        SkinModel* nskin = nullptr;
        // A skin that was painted on since it was put on the account still has the address, but is not what is worn.
        bool addressTaken = false;
        for (auto& skin : newSkins) {
            if (skin.getURL() != account.url) {
                continue;
            }
            addressTaken = true;
            if (worn.isNull() || skin.looksLike(worn)) {
                nskin = &skin;
                break;
            }
        }
        // The picture can be here without its address: it was put on the account, and only now the account says so.
        if (!nskin && !addressTaken) {
            for (auto& skin : newSkins) {
                if (skin.looksLike(worn)) {
                    nskin = &skin;
                    nskin->setURL(account.url);
                    needsSave = true;
                    break;
                }
            }
        }
        if (!nskin && !addressTaken && !unknown) {
            auto name = account.profileName + ".png";
            if (QFileInfo(dir.absoluteFilePath(name)).exists()) {
                name = QUrl(account.url).fileName() + ".png";
            }
            auto skinPath = dir.absoluteFilePath(name);
            if (skinTexture.loadFromData(account.data, "PNG") && skinTexture.save(skinPath)) {
                SkinModel s(skinPath);
                s.setModel(account.variant.toUpper() == "SLIM" ? SkinModel::SLIM : SkinModel::CLASSIC);
                s.setCapeId(account.cape);
                s.setURL(account.url);
                newSkins << s;
                needsSave = true;
            }
        } else if (nskin) {
            nskin->setCapeId(account.cape);
            nskin->setModel(account.variant.toUpper() == "SLIM" ? SkinModel::SLIM : SkinModel::CLASSIC);
        }
    }

    // What the index already names is not read a second time.
    QSet<QString> known;
    for (const SkinModel& skin : std::as_const(newSkins))
        known.insert(skin.name());
    for (const QJsonObject& entry : std::as_const(out.unopened))
        known.insert(entry["name"].toString());

    // if there are any untracked files...
    for (const QFileInfo& entry : folderContents) {
        if (!entry.isFile() || entry.suffix() != "png")
            continue;
        if (known.contains(entry.completeBaseName()))
            continue;

        const auto same = unchanged.constFind(entry.fileName());
        const SkinModel w = same != unchanged.constEnd() ? *same : SkinModel(entry.absoluteFilePath());
        if (w.isValid()) {
            known.insert(w.name());
            newSkins.append(w);
            needsSave = true;
        }
    }
    std::sort(newSkins.begin(), newSkins.end(),
              [](const SkinModel& a, const SkinModel& b) { return a.getPath().localeAwareCompare(b.getPath()) < 0; });
    out.needsSave = needsSave;
    return out;
}

void SkinList::adopt(const QString& path, const Listing& listing)
{
    QDir new_dir(path);
    if (!new_dir.exists())
        FS::ensureFolderPathExists(new_dir.absolutePath());
    if (m_isWatching)
        stopWatching();
    m_dir.setPath(path);
    m_dir.refresh();
    m_adopted = true;
    take(listing);
    m_isWatching = m_watcher->addPath(m_dir.absolutePath());
}

void SkinList::take(const Listing& listing)
{
    if (const QString path = indexIn(m_dir); m_index.path() != path) {
        m_index = KeptFile(path, tr("It could not be read, so your saved skins have classic arms and no cape until you set them again."));
    }
    if (listing.damaged) {
        m_index.damaged();
    } else if (listing.index == KeptFile::State::Read) {
        m_index.written();
    }
    // Once it has been read, what is here is as good as what it says.
    m_unread = listing.index == KeptFile::State::Unreadable && m_index.state() != KeptFile::State::Read;
    m_unopened = listing.unopened;
    beginResetModel();
    m_skinList = listing.skins;
    endResetModel();
    if (m_unread) {
        m_indexTimer.start(2000);
    } else if (listing.needsSave || listing.damaged) {
        save();
    }
}

bool SkinList::update()
{
    if (!m_adopted)
        return false;
    // What was changed while the index could not be read goes into it before it is read as a whole.
    const bool wasUnread = m_unread;
    writeIndex();
    if (wasUnread && !m_unread)
        return true;
    m_dir.refresh();
    take(readFolder(m_dir.absolutePath(), accountSkinOf(m_acct), m_skinList, m_dirty));
    return true;
}

void SkinList::directoryChanged(const QString& path)
{
    if (!m_adopted)
        return;
    QDir new_dir(path);
    if (!new_dir.exists())
        if (!FS::ensureFolderPathExists(new_dir.absolutePath()))
            return;
    if (m_dir.absolutePath() != new_dir.absolutePath()) {
        m_dir.setPath(path);
        m_dir.refresh();
        if (m_isWatching)
            stopWatching();
        startWatching();
    }
    update();
}

void SkinList::fileChanged(const QString& path)
{
    qDebug() << "Checking" << path;
    QFileInfo checkfile(path);
    if (!checkfile.exists())
        return;

    for (int i = 0; i < m_skinList.count(); i++) {
        if (m_skinList[i].getPath() == checkfile.absoluteFilePath()) {
            m_skinList[i].refresh();
            dataChanged(index(i), index(i));
            break;
        }
    }
}

QStringList SkinList::mimeTypes() const
{
    return { "text/uri-list" };
}

Qt::DropActions SkinList::supportedDropActions() const
{
    return Qt::CopyAction;
}

bool SkinList::dropMimeData(const QMimeData* data,
                            Qt::DropAction action,
                            [[maybe_unused]] int row,
                            [[maybe_unused]] int column,
                            [[maybe_unused]] const QModelIndex& parent)
{
    if (action == Qt::IgnoreAction)
        return true;
    // check if the action is supported
    if (!data || !(action & supportedDropActions()))
        return false;

    // files dropped from outside?
    if (data->hasUrls()) {
        auto urls = data->urls();
        QStringList skinFiles;
        for (auto url : urls) {
            // only local files may be dropped...
            if (!url.isLocalFile())
                continue;
            skinFiles << url.toLocalFile();
        }
        installSkins(skinFiles);
        return true;
    }
    return false;
}

Qt::ItemFlags SkinList::flags(const QModelIndex& index) const
{
    Qt::ItemFlags f = Qt::ItemIsDropEnabled | QAbstractListModel::flags(index);
    if (index.isValid()) {
        f |= (Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable);
    }
    return f;
}

QVariant SkinList::data(const QModelIndex& index, int role) const
{
    if (!index.isValid())
        return QVariant();

    int row = index.row();

    if (row < 0 || row >= m_skinList.size())
        return QVariant();
    auto skin = m_skinList[row];
    switch (role) {
        case Qt::SizeHintRole:
            return QSize(100, 36 + 30);
        case Qt::DecorationRole: {
            auto preview = skin.getPreview();
            if (preview.isNull()) {
                preview = skin.getTexture();
            }
            return preview;
        }
        case Qt::DisplayRole:
        case Qt::ToolTipRole:
        case Qt::UserRole:
        case Qt::EditRole:
            return skin.name();
        default:
            return QVariant();
    }
}

int SkinList::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_skinList.size();
}

void SkinList::installSkins(const QStringList& iconFiles)
{
    for (QString file : iconFiles)
        installSkin(file);
}

QString getUniqueFile(const QString& root, const QString& file)
{
    auto result = FS::PathCombine(root, file);
    if (!QFileInfo::exists(result)) {
        return result;
    }

    QString baseName = QFileInfo(file).completeBaseName();
    QString extension = QFileInfo(file).suffix();
    int tries = 0;
    while (QFileInfo::exists(result)) {
        if (++tries > 256)
            return {};

        QString key = QString("%1%2.%3").arg(baseName).arg(tries).arg(extension);
        result = FS::PathCombine(root, key);
    }

    return result;
}
QString SkinList::installSkin(const QString& file, const QString& name)
{
    if (file.isEmpty())
        return tr("Path is empty.");
    QFileInfo fileinfo(file);
    if (!fileinfo.exists())
        return tr("File doesn't exist.");
    if (!fileinfo.isFile())
        return tr("Not a file.");
    if (!fileinfo.isReadable())
        return tr("File is not readable.");
    if (fileinfo.suffix() != "png" || !SkinModel(fileinfo.absoluteFilePath()).isValid())
        return tr("Skin images must be 64x64 or 64x32 pixel PNG files.");

    QString target = getUniqueFile(m_dir.absolutePath(), name.isEmpty() ? fileinfo.fileName() : name);

    return QFile::copy(file, target) ? "" : tr("Unable to copy file");
}

int SkinList::getSkinIndex(const QString& key) const
{
    for (int i = 0; i < m_skinList.count(); i++) {
        if (m_skinList[i].name() == key) {
            return i;
        }
    }
    return -1;
}

const SkinModel* SkinList::skin(const QString& key) const
{
    int idx = getSkinIndex(key);
    if (idx == -1)
        return nullptr;
    return &m_skinList[idx];
}

SkinModel* SkinList::skin(const QString& key)
{
    int idx = getSkinIndex(key);
    if (idx == -1)
        return nullptr;
    return &m_skinList[idx];
}

bool SkinList::deleteSkin(const QString& key, bool trash)
{
    int idx = getSkinIndex(key);
    if (idx != -1) {
        auto s = m_skinList[idx];
        if (trash) {
            if (FS::trash(s.getPath(), nullptr)) {
                m_skinList.remove(idx);
                save();
                return true;
            }
        } else if (QFile::remove(s.getPath())) {
            m_skinList.remove(idx);
            save();
            return true;
        }
    }
    return false;
}

void SkinList::save()
{
    // A list that was never given its folder has nothing to say about it.
    if (!m_adopted)
        return;
    m_dirty = true;
    if (!m_held)
        writeIndex();
}

void SkinList::holdIndex(bool on)
{
    m_held = on;
    if (!on && m_dirty)
        writeIndex();
}

// What an index that could not be read before says about the skins, for those nobody has changed meanwhile.
bool SkinList::putUnder(const QByteArray& index)
{
    const QJsonDocument doc = QJsonDocument::fromJson(index);
    if (!doc.isObject()) {
        return false;
    }
    const QJsonArray entries = doc.object().value("skins").toArray();
    for (const QJsonValue& value : entries) {
        const QJsonObject entry = value.toObject();
        if (SkinModel* known = skin(entry["name"].toString())) {
            if (known->isBare()) {
                known->setDetails(entry);
            }
        } else if (QFileInfo::exists(pictureIn(m_dir, entry))) {
            m_unopened << entry;
        }
    }
    return true;
}

void SkinList::writeIndex()
{
    m_indexTimer.stop();
    const bool wasUnread = m_unread;
    if (!m_dirty && !wasUnread) {
        return;
    }
    const auto merge = [this](const QByteArray& data) { return putUnder(data); };
    if (!(m_dirty ? m_index.ready(merge) : m_index.tryAgain(merge))) {
        m_indexTimer.start(5000);
        return;
    }
    m_unread = false;
    if (m_dirty) {
        m_dirty = !writeNow();
        if (m_dirty) {
            m_indexTimer.start(5000);
        }
    }
    // Now it is known which skins are which, so what waited for that can be done.
    if (wasUnread && !signalsBlocked()) {
        update();
    }
}

bool SkinList::writeNow()
{
    QSet<QString> names;
    QJsonObject doc;
    QJsonArray arr;
    for (const auto& s : std::as_const(m_skinList)) {
        names.insert(s.name());
        arr << s.toJSON();
    }
    for (const auto& entry : std::as_const(m_unopened)) {
        const QString name = entry["name"].toString();
        if (!names.contains(name)) {
            names.insert(name);
            arr << entry;
        }
    }
    doc["skins"] = arr;
    if (const QString why = m_index.write(QJsonDocument(doc).toJson()); !why.isEmpty()) {
        qCritical() << "Failed to write skin index file :" << why;
        return false;
    }
    return true;
}

int SkinList::getSelectedAccountSkin()
{
    const auto& skin = m_acct->accountData()->minecraftProfile.skin;
    if (skin.url.isEmpty()) {
        return -1;
    }
    for (int i = 0; i < m_skinList.count(); i++) {
        if (m_skinList[i].getURL() == skin.url) {
            return i;
        }
    }
    return -1;
}

bool SkinList::setData(const QModelIndex& idx, const QVariant& value, int role)
{
    if (!idx.isValid() || role != Qt::EditRole) {
        return false;
    }

    int row = idx.row();
    if (row < 0 || row >= m_skinList.size())
        return false;
    auto& skin = m_skinList[row];
    auto newName = value.toString();
    if (skin.name() != newName) {
        if (!skin.rename(newName))
            return false;
        save();
    }
    return true;
}

void SkinList::updateSkin(SkinModel* s)
{
    auto done = false;
    for (auto i = 0; i < m_skinList.size(); i++) {
        if (m_skinList[i].getPath() == s->getPath()) {
            m_skinList[i].setCapeId(s->getCapeId());
            m_skinList[i].setModel(s->getModel());
            m_skinList[i].setURL(s->getURL());
            done = true;
            break;
        }
    }
    if (!done) {
        beginInsertRows(QModelIndex(), m_skinList.count(), m_skinList.count());
        m_skinList.append(*s);
        endInsertRows();
    }
    save();
}
