// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceModSettings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QtConcurrentRun>

#include <algorithm>
#include <utility>

#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "minecraft/MinecraftInstance.h"

namespace Portal {

namespace {

// Nobody reads on after this many answers, and a list this long still opens at once.
constexpr int kMostRows = 1500;
constexpr int kUndos = 50;

QString kindName(const ModConfig::Value& value)
{
    switch (value.kind) {
        case ModConfig::Kind::Toggle:
            return QStringLiteral("toggle");
        case ModConfig::Kind::Whole:
        case ModConfig::Kind::Decimal:
            return QStringLiteral("number");
        case ModConfig::Kind::Text:
            return value.choices.isEmpty() ? QStringLiteral("text") : QStringLiteral("choice");
        case ModConfig::Kind::List:
            return QStringLiteral("list");
        case ModConfig::Kind::Other:
            break;
    }
    return QStringLiteral("other");
}

// A file nobody claims has no id, and its name is not one of a mod.
QString ownerKey(const ModConfig::Settings& settings)
{
    return settings.modId.isEmpty() ? QLatin1Char('/') + settings.owner : settings.modId;
}

QString backupFolder(const QString& instanceRoot, const QString& shown)
{
    return FS::PathCombine(instanceRoot, QStringLiteral("backups/mod-settings"), QFileInfo(shown).path());
}

}  // namespace

// ---- The rows

QString ModSettingRows::heading(const Row& row) const
{
    const ModConfig::Settings& settings = m_all->at(row.file);
    QStringList parts;
    if (m_withOwner)
        parts.append(settings.owner);
    if (!settings.world.isEmpty())
        parts.append(tr("World %1").arg(settings.world));
    parts.append(QFileInfo(settings.shown).fileName());
    if (row.value >= 0) {
        const ModConfig::Value& value = settings.read->values().at(row.value);
        for (const QString& part : ModConfig::sectionsOf(value))
            parts.append(ModConfig::titleOf(part));
    }
    return parts.join(QStringLiteral("  \u203a  "));
}

QVariant ModSettingRows::data(const QModelIndex& index, int role) const
{
    if (!m_all || !index.isValid() || index.row() < 0 || index.row() >= m_shown.size())
        return {};
    const Row row = m_shown.at(index.row());
    const ModConfig::Settings& settings = m_all->at(row.file);
    if (role == FileRole)
        return row.file;
    if (role == GroupRole)
        return heading(row);
    if (row.value < 0) {
        switch (role) {
            case KindRole:
                return QStringLiteral("file");
            case TitleRole:
                return QFileInfo(settings.shown).fileName();
            case NoteRole:
                return tr("This file can only be changed in an editor.");
            case ChangedRole:
                return false;
            case ChoicesRole:
                return QStringList();
            case FromRole:
            case ToRole:
                return {};
            default:
                return QString();
        }
    }
    const ModConfig::Value& value = settings.read->values().at(row.value);
    switch (role) {
        case KeyRole:
            return value.key();
        case TitleRole:
            return ModConfig::titleOf(value);
        case KindRole:
            return kindName(value);
        case TextRole:
            return value.kind == ModConfig::Kind::Other ? QString::fromUtf8(settings.read->rawOf(value).left(200)).simplified() : value.text;
        case FromRole:
            return value.from ? QVariant(*value.from) : QVariant();
        case ToRole:
            return value.to ? QVariant(*value.to) : QVariant();
        case ChoicesRole: {
            // What is in the file is always one of them, also when the comment forgot it.
            QStringList choices = value.choices;
            if (!choices.isEmpty() && !choices.contains(value.text))
                choices.prepend(value.text);
            return choices;
        }
        case NoteRole:
            return value.comment;
        case ChangedRole:
            return ModConfig::isChanged(settings, value);
        case OriginalRole: {
            const ModConfig::Original original = ModConfig::originalOf(settings, value);
            if (original.of == ModConfig::Original::Of::Nobody)
                return QString();
            const QString text = original.text.isEmpty() ? tr("empty") : original.text;
            return (original.of == ModConfig::Original::Of::Pack ? tr("Back to what the pack has: %1") : tr("Back to the default: %1")).arg(text);
        }
        default:
            return {};
    }
}

QHash<int, QByteArray> ModSettingRows::roleNames() const
{
    return { { FileRole, "file" }, { KeyRole, "key" },         { TitleRole, "title" }, { GroupRole, "group" },     { KindRole, "kind" },        { TextRole, "text" },
             { FromRole, "from" }, { ToRole, "to" },           { ChoicesRole, "choices" }, { NoteRole, "note" }, { ChangedRole, "changed" }, { OriginalRole, "original" } };
}

void ModSettingRows::show(const QList<ModConfig::Settings>* all, const QList<Row>& rows, bool withOwner)
{
    const qsizetype before = m_shown.size();
    beginResetModel();
    m_all = all;
    m_shown = rows;
    m_withOwner = withOwner;
    endResetModel();
    if (before != m_shown.size())
        emit countChanged();
}

void ModSettingRows::fileChanged(int file)
{
    for (int i = 0; i < m_shown.size(); i++) {
        if (m_shown.at(i).file == file)
            emit dataChanged(index(i), index(i));
    }
}

void ModSettingRows::clear()
{
    show(nullptr, {}, false);
}

// ---- The files

InstanceModSettings::InstanceModSettings(QObject* parent) : QObject(parent), m_rows(new ModSettingRows(this)) {}

InstanceModSettings::~InstanceModSettings()
{
    if (m_stop)
        m_stop->store(true);
}

void InstanceModSettings::setInstance(InstanceItem* item)
{
    if (item == m_item)
        return;
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    close();
    m_item = item;
    m_waiting.clear();
    m_done.clear();
    m_copied.clear();
    m_owner.clear();
    m_wasLocked = locked();
    if (m_item) {
        connect(m_item, &InstanceItem::activityChanged, this, [this] {
            if (locked() == m_wasLocked)
                return;
            m_wasLocked = locked();
            emit lockedChanged();
            emit canUndoChanged();
            // The mods have just written theirs.
            if (!m_wasLocked && m_open)
                open();
        });
    }
    emit ownerChanged();
    emit lockedChanged();
    emit canUndoChanged();
}

bool InstanceModSettings::locked() const
{
    return m_item && (m_item->running() || m_item->launching());
}

void InstanceModSettings::setState(const QString& state)
{
    if (state == m_state)
        return;
    m_state = state;
    emit stateChanged();
}

void InstanceModSettings::open(const QString& modId)
{
    if (!m_item || !m_item->instance())
        return;
    m_open = true;
    if (m_stop)
        m_stop->store(true);
    m_stop = std::make_shared<std::atomic_bool>(false);
    if (!modId.isEmpty())
        setOwner(modId);
    if (m_all.isEmpty())
        setState(QStringLiteral("reading"));
    const QString game = m_item->instance()->gameRoot();
    const QString root = m_item->instance()->instanceRoot();
    const QString mods = m_item->instance()->modsRoot();
    (void)QtConcurrent::run([self = QPointer<InstanceModSettings>(this), stop = m_stop, game, root, mods] {
        const auto names = ModConfig::modNames(mods);
        const auto found = ModConfig::read(game, root, names, [stop] { return stop->load(); });
        QMetaObject::invokeMethod(
            qApp,
            [self, stop, found] {
                // A change on its way has the newer file with it.
                if (!self || stop->load() || self->m_writing)
                    return;
                self->m_rows->clear();
                self->m_all = found;
                self->tally();
                self->refresh();
                self->setState(found.isEmpty() ? QStringLiteral("none") : QStringLiteral("ready"));
            },
            Qt::QueuedConnection);
    });
}

// What was read can be a good deal of text, and nobody looks at it any more.
void InstanceModSettings::close()
{
    m_open = false;
    if (m_stop)
        m_stop->store(true);
    m_rows->clear();
    m_all.clear();
    m_owners.clear();
    m_changed = 0;
    m_changedIn.clear();
    setState({});
    emit ownersChanged();
    emit tallied();
}

void InstanceModSettings::tally()
{
    QVariantList owners;
    QSet<QString> seen;
    m_changed = 0;
    m_changedIn.clear();
    for (const ModConfig::Settings& settings : std::as_const(m_all)) {
        const QString key = ownerKey(settings);
        if (!seen.contains(key)) {
            seen.insert(key);
            owners.append(QVariantMap{ { QStringLiteral("id"), key }, { QStringLiteral("name"), settings.owner } });
        }
        const int changed = static_cast<int>(std::ranges::count_if(settings.read->values(), [&settings](const auto& value) { return ModConfig::isChanged(settings, value); }));
        m_changed += changed;
        m_changedIn[key] += changed;
    }
    if (owners != m_owners) {
        m_owners = owners;
        emit ownersChanged();
    }
    emit tallied();
    // One that was asked for by name stays, so the page can say that it has none.
    if (!owners.isEmpty() && m_owner.isEmpty()) {
        m_owner = owners.constFirst().toMap().value(QStringLiteral("id")).toString();
        emit ownerChanged();
    }
}

void InstanceModSettings::refresh()
{
    const QStringList words = m_query.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const bool everywhere = !words.isEmpty() || m_onlyChanged;
    const auto says = [](const QString& text, const QStringList& wanted) {
        return std::ranges::all_of(wanted, [&text](const QString& word) { return text.contains(word, Qt::CaseInsensitive); });
    };
    QList<ModSettingRows::Row> rows;
    bool cut = false;
    for (int i = 0; i < m_all.size() && !cut; i++) {
        const ModConfig::Settings& settings = m_all.at(i);
        if (!everywhere && ownerKey(settings) != m_owner)
            continue;
        if (!settings.editable()) {
            // An empty file has nothing for anybody.
            if (!m_onlyChanged && QFileInfo(settings.file).size() > 0 && says(settings.owner + QLatin1Char(' ') + settings.shown, words))
                rows.append({ i, -1 });
            continue;
        }
        const auto& values = settings.read->values();
        // The sections one after the other, and what stands in front of them first: TOML may go back and forth.
        QStringList sections;
        QHash<QString, QList<int>> in;
        for (int v = 0; v < values.size(); v++) {
            const ModConfig::Value& value = values.at(v);
            if (value.remark || (m_onlyChanged && !ModConfig::isChanged(settings, value)))
                continue;
            if (!words.isEmpty()) {
                const QString all = QStringList{ settings.owner, settings.shown, value.path.join(QLatin1Char(' ')), ModConfig::titleOf(value), value.comment,
                                                 value.text.left(400) }
                                        .join(QLatin1Char(' '));
                if (!says(all, words))
                    continue;
            }
            const QString section = ModConfig::sectionsOf(value).join(QChar(0x1f));
            if (!in.contains(section))
                sections.append(section);
            in[section].append(v);
        }
        for (const QString& section : std::as_const(sections)) {
            for (const int v : std::as_const(in[section])) {
                if (rows.size() >= kMostRows) {
                    cut = true;
                    break;
                }
                rows.append({ i, v });
            }
        }
    }
    m_rows->show(&m_all, rows, everywhere);
    if (cut != m_cut) {
        m_cut = cut;
        emit cutChanged();
    }
}

void InstanceModSettings::setOwner(const QString& owner)
{
    if (owner == m_owner)
        return;
    m_owner = owner;
    emit ownerChanged();
    refresh();
}

void InstanceModSettings::setQuery(const QString& query)
{
    if (query == m_query)
        return;
    m_query = query;
    emit queryChanged();
    refresh();
}

void InstanceModSettings::setOnlyChanged(bool on)
{
    if (on == m_onlyChanged)
        return;
    m_onlyChanged = on;
    emit onlyChangedChanged();
    refresh();
}

int InstanceModSettings::fileAt(const QString& path) const
{
    for (int i = 0; i < m_all.size(); i++) {
        if (m_all.at(i).file == path)
            return i;
    }
    return -1;
}

QString InstanceModSettings::set(int file, const QString& key, const QString& input)
{
    if (locked())
        return tr("Close the game first. Many mods write their settings when it closes.");
    if (file < 0 || file >= m_all.size() || !m_all.at(file).read)
        return tr("This setting is no longer there.");
    ModConfig::Settings& settings = m_all[file];
    const ModConfig::File::Changed changed = settings.read->with(key, input);
    if (!changed.ok())
        return changed.problem;
    if (changed.bytes == settings.read->bytes())
        return {};
    // Shown at once; should the write fail, the file is read again.
    settings.read = std::make_shared<const ModConfig::File>(ModConfig::File::parse(changed.bytes, settings.read->syntax()));
    m_rows->fileChanged(file);
    tally();
    m_waiting.append({ settings.file, key, input });
    writeNext();
    return {};
}

QString InstanceModSettings::reset(int file, const QString& key)
{
    if (file < 0 || file >= m_all.size() || !m_all.at(file).read)
        return tr("This setting is no longer there.");
    const ModConfig::Value* value = m_all.at(file).read->find(key);
    return value ? set(file, key, ModConfig::originalOf(m_all.at(file), *value).text) : tr("This setting is no longer there.");
}

void InstanceModSettings::writeNext()
{
    if (m_writing || m_waiting.isEmpty())
        return;
    if (!m_item || !m_item->instance() || locked()) {
        m_waiting.clear();
        emit failed(tr("The game started first, so the last change was not saved."));
        return;
    }
    m_writing = true;
    emit canUndoChanged();
    const Write next = m_waiting.takeFirst();
    const QDir game(m_item->instance()->gameRoot());
    const QString copies = m_copied.contains(next.file) ? QString() : backupFolder(m_item->instance()->instanceRoot(), game.relativeFilePath(next.file));
    (void)QtConcurrent::run([self = QPointer<InstanceModSettings>(this), item = m_item, next, copies] {
        const ModConfig::Saved saved = ModConfig::write(next.file, next.key, next.input, copies);
        QMetaObject::invokeMethod(
            qApp,
            [self, item, next, saved] {
                if (!self)
                    return;
                self->m_writing = false;
                if (item == self->m_item) {
                    if (saved.ok && saved.before != saved.after) {
                        self->m_copied.insert(next.file);
                        self->m_done.append({ next.file, saved });
                        if (self->m_done.size() > kUndos)
                            self->m_done.removeFirst();
                    }
                    self->wrote(next.file, saved);
                }
                emit self->canUndoChanged();
                self->writeNext();
                // Opened while the last change was still being written.
                if (!self->m_writing && self->m_state == QLatin1String("reading"))
                    self->open();
            },
            Qt::QueuedConnection);
    });
}

void InstanceModSettings::wrote(const QString& file, const ModConfig::Saved& saved)
{
    const int at = fileAt(file);
    const auto before = at >= 0 ? m_all.at(at).read : nullptr;
    if (!saved.ok) {
        m_waiting.removeIf([&file](const Write& write) { return write.file == file; });
        emit failed(saved.problem);
        if (at >= 0)
            m_all[at].read = ModConfig::readFile(file);
    } else if (at >= 0 && std::ranges::none_of(m_waiting, [&file](const Write& write) { return write.file == file; })) {
        m_all[at].read = std::make_shared<const ModConfig::File>(ModConfig::File::parse(saved.after, ModConfig::syntaxOf(file)));
    } else {
        return;
    }
    if (at < 0)
        return;
    // When something else has written the file meanwhile, its values are not the ones the rows stand for. Otherwise the
    // list stays where it is.
    const auto& now = m_all.at(at).read;
    if (before && std::ranges::equal(before->values(), now->values(), [](const auto& a, const auto& b) { return a.path == b.path; }))
        m_rows->fileChanged(at);
    else
        refresh();
    tally();
}

void InstanceModSettings::undo()
{
    if (!canUndo())
        return;
    m_writing = true;
    const Done last = m_done.takeLast();
    emit canUndoChanged();
    (void)QtConcurrent::run([self = QPointer<InstanceModSettings>(this), item = m_item, last] {
        const ModConfig::Saved saved = ModConfig::takeBack(last.file, last.saved);
        QMetaObject::invokeMethod(
            qApp,
            [self, item, last, saved] {
                if (!self)
                    return;
                self->m_writing = false;
                if (item == self->m_item)
                    self->wrote(last.file, saved);
                emit self->canUndoChanged();
                self->writeNext();
            },
            Qt::QueuedConnection);
    });
}

bool InstanceModSettings::hasSettings(const QString& modId, const QString& name) const
{
    if (!m_item || !m_item->instance() || modId.isEmpty())
        return false;
    const ModConfig::ModNames mod{ { modId, name } };
    const QDir config(FS::PathCombine(m_item->instance()->gameRoot(), QStringLiteral("config")));
    return std::ranges::any_of(config.entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot), [&mod](const QString& entry) { return !ModConfig::modOf(entry, mod).isEmpty(); });
}

void InstanceModSettings::openFile(int file)
{
    if (file >= 0 && file < m_all.size())
        DesktopServices::openPath(m_all.at(file).file);
}

}  // namespace Portal
