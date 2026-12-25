// SPDX-License-Identifier: GPL-3.0-only
#include "WardrobeHistory.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QStandardPaths>
#include <QtConcurrentRun>

#include "wardrobe/SkinFiles.h"
#include "wardrobe/SkinImports.h"

namespace Portal {

namespace {

QString day(qint64 ms)
{
    const QDate date = QDateTime::fromMSecsSinceEpoch(ms).date();
    const QDate today = QDate::currentDate();
    if (date == today)
        return WardrobeHistory::tr("today");
    if (date == today.addDays(-1))
        return WardrobeHistory::tr("yesterday");
    return QLocale().toString(date, date.year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
}

// "today", "yesterday" or "on 3 Dec", to follow a verb.
QString onDay(qint64 ms)
{
    const QDate date = QDateTime::fromMSecsSinceEpoch(ms).date();
    const QDate today = QDate::currentDate();
    if (date == today || date == today.addDays(-1))
        return day(ms);
    return WardrobeHistory::tr("on %1").arg(day(ms));
}

QByteArray readFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > Wardrobe::MaxSkinBytes)
        return {};
    return file.readAll();
}

}  // namespace

WardrobeHistory::WardrobeHistory(const QString& root, QObject* parent) : QAbstractListModel(parent), m_root(root)
{
    m_writer.setMaxThreadCount(1);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(600);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { writeNow(); });
}

WardrobeHistory::~WardrobeHistory()
{
    flush();
    m_writer.waitForDone();
    if (!m_temp.isEmpty())
        QDir(m_temp).removeRecursively();
}

int WardrobeHistory::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : count();
}

QHash<int, QByteArray> WardrobeHistory::roleNames() const
{
    return { { KeyRole, "key" },       { FileRole, "file" },       { SlimRole, "slim" },       { CapeRole, "capeId" },
             { LegacyRole, "legacy" }, { NameRole, "name" },       { TitleRole, "title" },     { DetailRole, "detail" },
             { WearingRole, "wearing" }, { DatedRole, "dated" },   { SpellsRole, "spells" },   { LastSeenRole, "lastSeen" },
             { SourcesRole, "sources" }, { GroupRole, "group" },   { ShelfRole, "shelfSkinId" },
             { TextureRole, "texture" } };
}

QVariant WardrobeHistory::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= count())
        return {};
    const Wardrobe::HistoryEntry& e = m_rows.at(index.row());
    switch (role) {
        case KeyRole:
            return e.key;
        case FileRole:
            return QUrl::fromLocalFile(m_history.picturePath(e.key));
        case SlimRole:
            return e.slim;
        case CapeRole:
            return e.capeId;
        case LegacyRole:
            return e.legacy;
        case NameRole:
            return e.name;
        case TitleRole:
            return title(e);
        case DetailRole:
            return detail(e);
        case WearingRole:
            return e.key == m_history.wearing() && e.dated();
        case DatedRole:
            return e.dated();
        case SpellsRole:
            return e.spells;
        case LastSeenRole:
            return double(e.lastSeen);
        case SourcesRole:
            return sources(e);
        case GroupRole:
            return group(e);
        case ShelfRole:
            return m_shelf.value(e.key);
        case TextureRole:
            return e.textureHash;
    }
    return {};
}

QString WardrobeHistory::title(const Wardrobe::HistoryEntry& e) const
{
    if (!e.dated())
        return e.name.isEmpty() ? tr("Date not known") : e.name;
    if (e.key == m_history.wearing())
        return tr("On your account now");
    return tr("Last seen %1").arg(day(e.lastSeen));
}

QString WardrobeHistory::detail(const Wardrobe::HistoryEntry& e) const
{
    if (!e.dated())
        return e.name.isEmpty() ? tr("Portal hasn't seen it in use") : tr("Date not known");
    const QString times = e.spells > 1 ? tr("Worn %1 times").arg(e.spells) : QString();
    QString when;
    if (e.key == m_history.wearing())
        when = e.spells > 1 ? tr("this time since %1").arg(day(e.lastOn)) : tr("Seen on it since %1").arg(day(e.lastOn));
    else if (e.spells > 1)
        when = tr("first seen %1").arg(day(e.firstSeen));
    else if (QDateTime::fromMSecsSinceEpoch(e.lastOn).date() != QDateTime::fromMSecsSinceEpoch(e.lastSeen).date())
        when = tr("Seen from %1").arg(day(e.lastOn));
    else
        when = tr("Seen once");
    return times.isEmpty() ? when : times + QStringLiteral(", ") + when;
}

QVariantList WardrobeHistory::sources(const Wardrobe::HistoryEntry& e) const
{
    QVariantList out;
    for (const Wardrobe::HistorySource& s : e.sources) {
        QString label;
        QString full;
        if (s.kind == QLatin1String("portal")) {
            label = tr("Seen by Portal");
            full = tr("Portal first saw your account wearing it %1.").arg(onDay(s.when));
        } else if (s.kind == QLatin1String("kept")) {
            label = tr("Skins folder");
            full = tr("From Portal's skins folder on this PC. An account wore it at some point; which one and when is not known.");
        } else if (s.kind == QLatin1String("official")) {
            label = tr("Official launcher");
            full = tr("From the skins the official Minecraft Launcher keeps on this PC. You picked it as one you wore.");
        } else {
            label = s.detail.isEmpty() ? tr("Another launcher") : s.detail;
            full = tr("From %1 on this PC. You picked it as one you wore.").arg(label);
        }
        out.append(QVariantMap{ { "kind", s.kind }, { "label", label }, { "full", full } });
    }
    return out;
}

QString WardrobeHistory::group(const Wardrobe::HistoryEntry& e) const
{
    if (!e.dated())
        return tr("Before Portal kept a history");
    const QDate date = QDateTime::fromMSecsSinceEpoch(e.lastSeen).date();
    return QLocale().toString(date, QStringLiteral("MMMM yyyy"));
}

int WardrobeHistory::witnessed() const
{
    int n = 0;
    for (const Wardrobe::HistoryEntry& e : m_rows)
        n += e.dated() ? 1 : 0;
    return n;
}

void WardrobeHistory::setState(const QString& state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
}

// ---- the account and its record

void WardrobeHistory::setAccount(const QString& state, const QString& profileId, const QString& name)
{
    const QString folder = Wardrobe::historyFolderName(profileId);
    const bool same = folder == m_profile && !folder.isEmpty();
    m_accountName = name;
    if (same && state == QLatin1String("ready")) {
        if (m_state != QLatin1String("loading"))
            setState(state);
        emit stateChanged();
        return;
    }
    // Leaving an account: what it had is written before anything else is read.
    flush();
    m_waiting.clear();
    // What was taken out belongs to the account being left, so it cannot be put back into another one.
    m_undo.clear();
    dropCandidates();
    beginResetModel();
    m_history = Wardrobe::SkinHistory();
    m_rows.clear();
    m_profile.clear();
    endResetModel();
    emit countChanged();
    if (state != QLatin1String("ready") || folder.isEmpty()) {
        m_loadSerial++;
        setState(state);
        emit stateChanged();
        return;
    }

    m_profile = folder;
    setState(QStringLiteral("loading"));
    const int serial = ++m_loadSerial;
    QPointer<WardrobeHistory> self(this);
    const QString path = QDir(m_root).filePath(folder);
    (void)QtConcurrent::run([self, serial, path] {
        Wardrobe::SkinHistory history(path);
        history.load();
        QMetaObject::invokeMethod(
            qApp,
            [self, serial, history] {
                if (self)
                    self->loaded(serial, history);
            },
            Qt::QueuedConnection);
    });
}

void WardrobeHistory::loaded(int serial, const Wardrobe::SkinHistory& history)
{
    if (serial != m_loadSerial)
        return;
    beginResetModel();
    m_history = history;
    m_rows = m_history.entries();
    endResetModel();
    setState(QStringLiteral("ready"));
    emit stateChanged();
    const auto waiting = std::exchange(m_waiting, {});
    for (const auto& step : waiting)
        step();
    emit countChanged();
}

void WardrobeHistory::sawWorn(const QByteArray& png, const QString& url, bool slim, const QString& capeId, const QString& how)
{
    if (m_profile.isEmpty() || png.isEmpty())
        return;
    const qint64 at = QDateTime::currentMSecsSinceEpoch();
    if (m_state == QLatin1String("loading")) {
        // Only the latest sighting matters while waiting; it carries the time it was made.
        m_waiting = { [this, png, url, slim, capeId, how, at] {
            if (m_history.sawWorn(png, url, slim, capeId, at, how))
                changed();
        } };
        return;
    }
    const QString before = m_history.wearing();
    const qsizetype rows = m_history.entries().size();
    if (m_history.sawWorn(png, url, slim, capeId, at, how) || before != m_history.wearing() || rows != m_history.entries().size())
        changed();
}

void WardrobeHistory::setShelf(const QHash<QString, QString>& skinByDigest)
{
    if (skinByDigest == m_shelf)
        return;
    m_shelf = skinByDigest;
    if (count() > 0)
        emit dataChanged(index(0), index(count() - 1), { ShelfRole });
}

void WardrobeHistory::changed()
{
    sync();
    emit countChanged();
    scheduleSave();
}

void WardrobeHistory::sync()
{
    const QList<Wardrobe::HistoryEntry>& next = m_history.entries();
    QSet<QString> wanted;
    for (const Wardrobe::HistoryEntry& e : next)
        wanted.insert(e.key);
    // What went, from the end so the rows before keep their numbers.
    for (int i = int(m_rows.size()) - 1; i >= 0; i--) {
        if (!wanted.contains(m_rows.at(i).key)) {
            beginRemoveRows(QModelIndex(), i, i);
            m_rows.removeAt(i);
            endRemoveRows();
        }
    }
    // Then row by row into the new order: a row that is further down moves up, one that is new comes in.
    for (int j = 0; j < next.size(); j++) {
        if (j < m_rows.size() && m_rows.at(j).key == next.at(j).key) {
            m_rows[j] = next.at(j);
            continue;
        }
        int from = -1;
        for (int k = j + 1; k < m_rows.size(); k++) {
            if (m_rows.at(k).key == next.at(j).key) {
                from = k;
                break;
            }
        }
        if (from >= 0) {
            beginMoveRows(QModelIndex(), from, from, QModelIndex(), j);
            m_rows.move(from, j);
            endMoveRows();
            m_rows[j] = next.at(j);
        } else {
            beginInsertRows(QModelIndex(), j, j);
            m_rows.insert(j, next.at(j));
            endInsertRows();
        }
    }
    // Words like "On your account now" and "Last seen" change with the skin worn, so every row is asked again.
    if (!m_rows.isEmpty())
        emit dataChanged(index(0), index(int(m_rows.size()) - 1));
}

void WardrobeHistory::scheduleSave()
{
    m_saveTimer.start(600);
}

void WardrobeHistory::writeNow()
{
    m_saveTimer.stop();
    if (!m_history.isDirty() || m_profile.isEmpty())
        return;
    if (!m_history.readyToSave()) {
        m_saveTimer.start(5000);
        return;
    }
    const QByteArray bytes = m_history.serialize();
    const QString path = m_history.filePath();
    // Marked clean now; a write that fails marks it again and is tried once more in a while.
    m_history.markSaved();
    m_writes++;
    QPointer<WardrobeHistory> self(this);
    (void)QtConcurrent::run(&m_writer, [self, bytes, path] {
        if (Wardrobe::SkinHistory::writeWhole(path, bytes))
            return;
        QMetaObject::invokeMethod(
            qApp,
            [self, path] {
                if (self && self->m_history.filePath() == path) {
                    self->m_history.markDirty();
                    self->m_saveTimer.start(5000);
                }
            },
            Qt::QueuedConnection);
    });
}

void WardrobeHistory::flush()
{
    writeNow();
    m_writer.waitForDone();
}

// ---- reading and taking out

QVariant WardrobeHistory::entry(const QString& key) const
{
    const int row = indexOfKey(key);
    if (row < 0)
        return QVariant::fromMetaType(QMetaType::fromType<std::nullptr_t>());
    QVariantMap out;
    const QHash<int, QByteArray> roles = roleNames();
    for (auto it = roles.constBegin(); it != roles.constEnd(); ++it)
        out.insert(QString::fromLatin1(it.value()), data(index(row), it.key()));
    return out;
}

int WardrobeHistory::indexOfKey(const QString& key) const
{
    for (int i = 0; i < m_rows.size(); i++) {
        if (m_rows.at(i).key == key)
            return i;
    }
    return -1;
}

QString WardrobeHistory::keyAt(int row) const
{
    return row >= 0 && row < count() ? m_rows.at(row).key : QString();
}

QByteArray WardrobeHistory::picture(const QString& key) const
{
    return m_history.find(key) ? readFile(m_history.picturePath(key)) : QByteArray();
}

void WardrobeHistory::remove(const QString& key)
{
    const auto taken = m_history.remove({ key });
    if (taken.isEmpty())
        return;
    const int token = ++m_undoToken;
    m_undo.insert(token, taken);
    m_undo.remove(token - 5);
    changed();
    emit removed(token, int(taken.size()));
}

int WardrobeHistory::clearAll()
{
    const auto taken = m_history.clear();
    if (taken.isEmpty())
        return 0;
    const int token = ++m_undoToken;
    m_undo.insert(token, taken);
    m_undo.remove(token - 5);
    changed();
    emit removed(token, int(taken.size()));
    return token;
}

void WardrobeHistory::undo(int token)
{
    const auto taken = m_undo.take(token);
    if (taken.isEmpty() || m_profile.isEmpty() || m_state != QLatin1String("ready"))
        return;
    m_history.restore(taken);
    changed();
}

// ---- what this PC has

QString WardrobeHistory::tempDir()
{
    if (m_temp.isEmpty()) {
        m_temp = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                     .filePath(QStringLiteral("portal-history-%1").arg(QCoreApplication::applicationPid()));
        QDir().mkpath(m_temp);
    }
    return m_temp;
}

void WardrobeHistory::scan(const QString& roaming, const QString& ownFolder, const QList<OwnSkin>& own, bool oneAccount)
{
    const int serial = ++m_scanSerial;
    m_scanning = true;
    m_candidates.clear();
    m_found.clear();
    emit candidatesChanged();
    QPointer<WardrobeHistory> self(this);
    (void)QtConcurrent::run([self, serial, roaming, ownFolder, own, oneAccount] {
        QList<Found> found;
        int unreadable = 0;
        for (const OwnSkin& skin : own) {
            const QByteArray png = readFile(skin.path);
            const Wardrobe::Check check = Wardrobe::checkData(png);
            const QString key = check.ok ? Wardrobe::pictureDigest(png) : QString();
            if (key.isEmpty()) {
                unreadable++;
                continue;
            }
            // Only a skin an account brought in says anything about what was worn; the rest of the
            // folder is what the person collected, so it is offered without a tick.
            found.append({ key, skin.name, QStringLiteral("kept"), QString(), png, skin.slim, skin.fromAccount && oneAccount, skin.kept });
        }
        for (const Wardrobe::FoundSkin& skin : Wardrobe::findLauncherSkins(roaming, ownFolder)) {
            const bool official = skin.launcher == QLatin1String("Minecraft Launcher");
            found.append({ skin.digest, skin.name, official ? QStringLiteral("official") : QStringLiteral("launcher"), official ? QString() : skin.launcher,
                           skin.png, skin.slim, false, 0 });
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, serial, found, unreadable] {
                if (self)
                    self->scanned(serial, found, unreadable);
            },
            Qt::QueuedConnection);
    });
}

void WardrobeHistory::scanned(int serial, const QList<Found>& found, int unreadable)
{
    if (serial != m_scanSerial)
        return;
    m_scanning = false;
    m_unreadable = unreadable;
    m_candidates.clear();
    m_found.clear();
    // One row per picture; every place it was found is named on it and credited when it goes in.
    QStringList order;
    QHash<QString, QList<Found>> byKey;
    for (const Found& f : found) {
        if (!byKey.contains(f.key))
            order.append(f.key);
        byKey[f.key].append(f);
    }
    const QDir temp(tempDir());
    for (const QString& key : std::as_const(order)) {
        const QList<Found>& all = byKey[key];
        QStringList where;
        bool likely = false;
        QString name;
        for (const Found& f : all) {
            const QString label = f.kind == QLatin1String("kept") ? tr("Portal's skins folder") : f.kind == QLatin1String("official") ? tr("Official launcher") : f.detail;
            if (!where.contains(label))
                where.append(label);
            likely = likely || f.likely;
            if (name.isEmpty())
                name = f.name;
        }
        const QString path = temp.filePath(QStringLiteral("found-") + key + QStringLiteral(".png"));
        if (!QFile::exists(path)) {
            QFile out(path);
            if (out.open(QIODevice::WriteOnly))
                out.write(all.first().png);
        }
        for (const Found& f : all)
            m_found.insert(key, f);
        const bool inHistory = indexOfKey(key) >= 0;
        m_candidates.append(QVariantMap{ { "key", key },
                                         { "name", name },
                                         { "where", where.join(QStringLiteral(", ")) },
                                         { "file", QUrl::fromLocalFile(path) },
                                         { "slim", all.first().slim },
                                         { "likely", likely && !inHistory },
                                         { "inHistory", inHistory } });
    }
    emit candidatesChanged();
}

int WardrobeHistory::addCandidates(const QStringList& keys)
{
    int added = 0;
    for (const QString& key : keys) {
        bool any = false;
        for (const Found& f : m_found.values(key))
            any = m_history.addFound(f.png, f.slim, f.kind, f.detail, f.name, f.kept) || any;
        added += any ? 1 : 0;
    }
    if (added > 0) {
        changed();
        for (int i = 0; i < m_candidates.size(); i++) {
            QVariantMap row = m_candidates.at(i).toMap();
            if (keys.contains(row.value("key").toString())) {
                row["inHistory"] = true;
                row["likely"] = false;
                m_candidates[i] = row;
            }
        }
        emit candidatesChanged();
    }
    return added;
}

void WardrobeHistory::dropCandidates()
{
    m_scanSerial++;
    const bool had = !m_candidates.isEmpty() || m_scanning;
    m_candidates.clear();
    m_found.clear();
    m_scanning = false;
    if (had)
        emit candidatesChanged();
}

#ifdef LAUNCHER_UI_DRIVER
QVariantMap WardrobeHistory::labState() const
{
    return QVariantMap{ { "state", m_state },     { "count", count() },         { "witnessed", witnessed() }, { "wearing", m_history.wearing() },
                        { "folder", m_history.folder() }, { "writes", m_writes }, { "candidates", m_candidates.size() }, { "setAside", setAside() } };
}
#endif

}  // namespace Portal
