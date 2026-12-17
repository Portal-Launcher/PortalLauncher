// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceOptions.h"

#include <QCoreApplication>
#include <QtConcurrentRun>
#include <utility>

#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceItem.h"
#include "ShellNotice.h"
#include "minecraft/MinecraftInstance.h"

namespace Portal {

namespace {

QString kindName(GameOptions::Kind kind)
{
    switch (kind) {
        case GameOptions::Kind::Toggle:
            return QStringLiteral("toggle");
        case GameOptions::Kind::Slider:
            return QStringLiteral("slider");
        case GameOptions::Kind::Number:
            return QStringLiteral("number");
        case GameOptions::Kind::Choice:
            return QStringLiteral("choice");
        case GameOptions::Kind::Key:
            return QStringLiteral("key");
        case GameOptions::Kind::List:
            return QStringLiteral("list");
        case GameOptions::Kind::Text:
            break;
    }
    return QStringLiteral("text");
}

QVariantList choiceList(const QList<GameOptions::Choice>& choices)
{
    QVariantList out;
    for (const auto& choice : choices)
        out.append(QVariantMap{ { QStringLiteral("value"), choice.value }, { QStringLiteral("label"), choice.label } });
    return out;
}

GameOptions::ScanCodes scanCodes()
{
#if defined(Q_OS_WIN)
    return GameOptions::ScanCodes::Windows;
#elif defined(Q_OS_LINUX)
    return GameOptions::ScanCodes::Evdev;
#else
    return GameOptions::ScanCodes::None;
#endif
}

}  // namespace

// ---- The rows

QVariant OptionRows::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_shown.size())
        return {};
    const GameOptions::Option& option = m_all.at(m_shown.at(index.row()));
    switch (role) {
        case KeyRole:
            return option.key;
        case TitleRole:
            return option.title;
        case GroupRole:
            return GameOptions::groupTitle(option.group);
        case KindRole:
            return kindName(option.kind);
        case ValueRole:
            return option.value;
        case ShownRole:
            return option.shown;
        case TextRole:
            return option.text;
        case NumberRole:
            return option.number;
        case FromRole:
            return option.from;
        case ToRole:
            return option.to;
        case StepRole:
            return option.step;
        case ChoicesRole:
            return choiceList(option.choices);
        case ClashRole:
            return option.clashes.join(QStringLiteral(", "));
        default:
            return {};
    }
}

QHash<int, QByteArray> OptionRows::roleNames() const
{
    return { { KeyRole, "key" },       { TitleRole, "title" },   { GroupRole, "group" },     { KindRole, "kind" },  { ValueRole, "value" },
             { ShownRole, "shown" },   { TextRole, "text" },     { NumberRole, "number" },   { FromRole, "from" },  { ToRole, "to" },
             { StepRole, "stepSize" }, { ChoicesRole, "choices" }, { ClashRole, "clash" } };
}

bool OptionRows::matches(const GameOptions::Option& option, const QStringList& words)
{
    for (const QString& word : words) {
        if (!option.title.contains(word, Qt::CaseInsensitive) && !option.key.contains(word, Qt::CaseInsensitive) &&
            !option.shown.contains(word, Qt::CaseInsensitive) && !GameOptions::groupTitle(option.group).contains(word, Qt::CaseInsensitive))
            return false;
    }
    return true;
}

QList<int> OptionRows::filtered() const
{
    QList<int> out;
    out.reserve(m_all.size());
    for (int i = 0; i < m_all.size(); i++) {
        if (matches(m_all.at(i), m_words))
            out.append(i);
    }
    return out;
}

void OptionRows::setOptions(const QList<GameOptions::Option>& options)
{
    // After a change the same settings come back with one new value; the list stays where it is then.
    bool same = options.size() == m_all.size();
    for (int i = 0; same && i < options.size(); i++)
        same = options.at(i).key == m_all.at(i).key && options.at(i).kind == m_all.at(i).kind;
    if (same) {
        m_all = options;
        if (!m_shown.isEmpty())
            emit dataChanged(index(0), index(static_cast<int>(m_shown.size()) - 1));
        return;
    }
    beginResetModel();
    m_all = options;
    m_shown = filtered();
    endResetModel();
    emit countChanged();
}

void OptionRows::setQuery(const QString& query)
{
    m_words = query.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const QList<int> shown = filtered();
    if (shown == m_shown)
        return;
    beginResetModel();
    m_shown = shown;
    endResetModel();
    emit countChanged();
}

const GameOptions::Option* OptionRows::find(const QString& key) const
{
    for (const auto& option : m_all) {
        if (option.key == key)
            return &option;
    }
    return nullptr;
}

// ---- The file

InstanceOptions::InstanceOptions(QObject* parent) : QObject(parent), m_rows(new OptionRows(this)) {}

QObject* InstanceOptions::instance() const
{
    return m_item;
}

QString InstanceOptions::path() const
{
    return m_item && m_item->instance() ? FS::PathCombine(m_item->instance()->gameRoot(), QStringLiteral("options.txt")) : QString();
}

bool InstanceOptions::locked() const
{
    return m_item && (m_item->running() || m_item->launching());
}

void InstanceOptions::setInstance(QObject* instance)
{
    auto* item = qobject_cast<InstanceItem*>(instance);
    if (item == m_item)
        return;
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    m_item = item;
    ++m_generation;
    m_waiting.clear();
    m_last = {};
    m_copied = false;
    m_state.clear();
    m_document = {};
    m_rows->setOptions({});
    if (m_item) {
        connect(m_item, &InstanceItem::activityChanged, this, [this] {
            if (locked() == m_wasLocked)
                return;
            m_wasLocked = locked();
            emit lockedChanged();
            emit canUndoChanged();
            // The game has just written it.
            if (!m_wasLocked && m_active)
                reread();
        });
        connect(m_item, &InstanceItem::detailsChanged, this, &InstanceOptions::graphicsChanged);
    }
    m_wasLocked = locked();
    emit instanceChanged();
    emit stateChanged();
    emit lockedChanged();
    emit canUndoChanged();
    emit graphicsChanged();
    if (m_active)
        reread();
}

void InstanceOptions::setActive(bool on)
{
    if (on == m_active)
        return;
    m_active = on;
    emit activeChanged();
    if (on)
        reread();
}

void InstanceOptions::setQuery(const QString& query)
{
    if (query == m_query)
        return;
    m_query = query;
    m_rows->setQuery(query);
    emit queryChanged();
}

void InstanceOptions::reread()
{
    const QString file = path();
    if (file.isEmpty())
        return;
    const int generation = m_generation;
    QPointer<InstanceOptions> self(this);
    (void)QtConcurrent::run([self, file, generation] {
        const GameOptions::Contents contents = GameOptions::read(file);
        QMetaObject::invokeMethod(
            qApp,
            [self, contents, generation] {
                // A change on its way brings the newer file with it.
                if (self && generation == self->m_generation && !self->m_writing)
                    self->show(contents);
            },
            Qt::QueuedConnection);
    });
}

void InstanceOptions::show(const GameOptions::Contents& contents)
{
    const QString state = contents.state == GameOptions::Contents::State::Ready     ? QStringLiteral("ready")
                          : contents.state == GameOptions::Contents::State::Missing ? QStringLiteral("missing")
                                                                                    : QStringLiteral("unreadable");
    m_document = Sync::OptionsDocument::parse(contents.bytes, Sync::OptionsDocument::Syntax::ColonLines);
    for (auto it = m_waiting.begin(); it != m_waiting.end(); ++it)
        m_document.setValue(it.key(), it.value());
    refreshRows();
    if (state != m_state) {
        m_state = state;
        emit stateChanged();
    }
}

void InstanceOptions::refreshRows()
{
    m_rows->setOptions(GameOptions::options(m_document));
    emit graphicsChanged();
}

QString InstanceOptions::set(const QString& key, const QString& input)
{
    if (locked())
        return tr("Close the game first. Minecraft writes this file when it closes.");
    const GameOptions::Option* option = m_rows->find(key);
    if (!option)
        return tr("This setting is not in options.txt.");
    const GameOptions::Value value = GameOptions::valueFor(*option, input);
    if (!value.ok())
        return value.problem;
    if (value.text == option->value)
        return {};
    // Shown at once; should the write fail, the file is read again.
    m_waiting.insert(key, value.text);
    m_document.setValue(key, value.text);
    refreshRows();
    writeNext();
    return {};
}

void InstanceOptions::writeNext()
{
    if (m_writing || m_waiting.isEmpty())
        return;
    const QString file = path();
    if (file.isEmpty() || locked()) {
        m_waiting.clear();
        return;
    }
    m_writing = true;
    const QMap<QString, QString> values = std::exchange(m_waiting, {});
    const QString backups = m_copied ? QString() : FS::PathCombine(m_item->instance()->instanceRoot(), QStringLiteral("backups/options"));
    const int generation = m_generation;
    QPointer<InstanceOptions> self(this);
    (void)QtConcurrent::run([self, file, values, backups, generation] {
        const GameOptions::Saved saved = GameOptions::write(file, values, backups);
        QMetaObject::invokeMethod(
            qApp,
            [self, saved, generation] {
                if (!self)
                    return;
                self->m_writing = false;
                if (generation == self->m_generation)
                    self->wrote(saved);
                self->writeNext();
            },
            Qt::QueuedConnection);
    });
}

void InstanceOptions::wrote(const GameOptions::Saved& saved)
{
    if (!saved.ok) {
        m_waiting.clear();
        say(QStringLiteral("error"), tr("The setting was not saved"), saved.problem);
        reread();
        return;
    }
    if (saved.before != saved.after) {
        m_copied = true;
        m_last = saved;
        emit canUndoChanged();
    }
    GameOptions::Contents contents;
    contents.state = GameOptions::Contents::State::Ready;
    contents.bytes = saved.after;
    show(contents);
}

void InstanceOptions::undo()
{
    const QString file = path();
    if (!m_last.ok || m_writing || locked() || file.isEmpty())
        return;
    m_writing = true;
    const GameOptions::Saved last = std::exchange(m_last, {});
    emit canUndoChanged();
    const int generation = m_generation;
    QPointer<InstanceOptions> self(this);
    (void)QtConcurrent::run([self, file, last, generation] {
        const GameOptions::Saved saved = GameOptions::takeBack(file, last);
        QMetaObject::invokeMethod(
            qApp,
            [self, saved, generation] {
                if (!self)
                    return;
                self->m_writing = false;
                if (generation == self->m_generation) {
                    self->wrote(saved);
                    // Undoing the undo is making the change again.
                    self->m_last = {};
                    emit self->canUndoChanged();
                }
                self->writeNext();
            },
            Qt::QueuedConnection);
    });
}

bool InstanceOptions::graphicsOffered() const
{
    return m_item && m_item->versionKnown() && GameOptions::offersGraphicsChoice(m_item->mcVersion());
}

QString InstanceOptions::graphics() const
{
    const GameOptions::Option* option = m_rows->find(GameOptions::GraphicsKey);
    return option ? option->value : QString();
}

QVariantList InstanceOptions::graphicsChoices() const
{
    const GameOptions::Option* option = m_rows->find(GameOptions::GraphicsKey);
    return option ? choiceList(option->choices) : QVariantList();
}

QString InstanceOptions::sliderWords(const QString& key, double number) const
{
    const GameOptions::Option* option = m_rows->find(key);
    return option ? GameOptions::sliderWords(*option, number) : QString();
}

QString InstanceOptions::keyPressed(const QString& key, int qtKey, int modifiers, double scanCode) const
{
    const GameOptions::Option* option = m_rows->find(key);
    return option ? GameOptions::keyFor(qtKey, (modifiers & Qt::KeypadModifier) != 0, static_cast<quint32>(scanCode), scanCodes(),
                                        GameOptions::isLegacyKey(option->value))
                  : QString();
}

QString InstanceOptions::mousePressed(const QString& key, int button) const
{
    const GameOptions::Option* option = m_rows->find(key);
    return option ? GameOptions::mouseFor(button, GameOptions::isLegacyKey(option->value)) : QString();
}

QString InstanceOptions::unbound(const QString& key) const
{
    const GameOptions::Option* option = m_rows->find(key);
    return option ? GameOptions::unbound(GameOptions::isLegacyKey(option->value)) : QString();
}

void InstanceOptions::openFile()
{
    if (const QString file = path(); !file.isEmpty())
        DesktopServices::openPath(file);
}

}  // namespace Portal
