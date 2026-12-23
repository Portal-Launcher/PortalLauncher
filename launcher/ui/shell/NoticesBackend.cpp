// SPDX-License-Identifier: GPL-3.0-only
#include "NoticesBackend.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPointer>
#include <QThread>

#include <algorithm>
#include <functional>

#include "Application.h"
#include "DesktopNote.h"
#include "FileSystem.h"
#include "ShellApp.h"
#include "ShellWindow.h"

namespace Portal {

namespace {

// Several things found out at the same moment (a start, a friend list that arrives) are one message.
constexpr int GATHER_MS = 1200;
// After a game its window has just closed and the player is looking at something else.
constexpr int AFTER_GAME_MS = 2500;
constexpr int SAVE_MS = 800;

const QString OPEN = QStringLiteral("notices.open:");
const QString LIST = QStringLiteral("notices.list");
const QString UNDO = QStringLiteral("notices.undo:");
const QString SHORT = QStringLiteral("notices.short:");

// The other answer of one that is only put away by it.
const QString AWAY = QStringLiteral("notices.away");

const QString YES = QStringLiteral("yes");
const QString NO = QStringLiteral("no");

constexpr qint64 READY_FOR_MS = 7LL * 24 * 3600 * 1000;
// A refusal goes out when its message leaves. This is for when no message is ever shown.
constexpr int REFUSED_FOR_MS = 90 * 1000;

qint64 now()
{
    return QDateTime::currentMSecsSinceEpoch();
}

// On the window's thread, whoever calls. Dropped when the launcher is on its way out.
void onMain(std::function<void()> work)
{
    QCoreApplication* app = QCoreApplication::instance();
    if (!app)
        return;
    if (QThread::currentThread() == app->thread())
        work();
    else
        QMetaObject::invokeMethod(app, std::move(work), Qt::QueuedConnection);
}

}  // namespace

NoticeCentre* NoticeCentre::get()
{
    static QPointer<NoticeCentre> s_centre;
    if (!s_centre && !QCoreApplication::closingDown())
        s_centre = new NoticeCentre(QCoreApplication::instance());
    return s_centre;
}

NoticeCentre::NoticeCentre(QObject* parent) : QObject(parent), m_file(FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("portal-notices.json")))
{
    // Losing this file loses which news is old, nothing a player made: it starts again without a word.
    if (const auto data = m_file.read(); data && !m_book.fromJson(QJsonDocument::fromJson(*data).object()))
        m_file.damaged();

    m_book.setPlaying(!APPLICATION->updatesAreAllowed());
    connect(APPLICATION, &Application::updateAllowedChanged, this, [this](bool idle) {
        m_book.setPlaying(!idle);
        emit holdingChanged();
        if (idle)
            m_speak.start(AFTER_GAME_MS);
    });

    m_speak.setSingleShot(true);
    connect(&m_speak, &QTimer::timeout, this, &NoticeCentre::speak);
    m_save.setSingleShot(true);
    connect(&m_save, &QTimer::timeout, this, &NoticeCentre::save);
    m_end.setSingleShot(true);
    connect(&m_end, &QTimer::timeout, this, [this] { apply([this] { return m_book.tidy(now()); }); });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        if (m_save.isActive()) {
            m_save.stop();
            save();
        }
    });
    if (m_book.count() > 0)
        touched();
}

void NoticeCentre::tell(const Notices::Notice& notice)
{
    onMain([notice] {
        if (NoticeCentre* centre = get())
            centre->apply([&] { return centre->m_book.tell(notice, now()); });
    });
}

void NoticeCentre::settle(const QString& key)
{
    onMain([key] {
        if (NoticeCentre* centre = get())
            centre->apply([&] { return centre->m_book.settle(key); });
    });
}

void NoticeCentre::settleAll(const QString& prefix)
{
    onMain([prefix] {
        if (NoticeCentre* centre = get())
            centre->apply([&] { return centre->m_book.settleAll(prefix); });
    });
}

bool NoticeCentre::quick(qint64 started)
{
    // Behind other windows, or with a game over it, a message would come and go unseen.
    return App::current() && started > 0 && now() - started < LONG_WORK_MS && get() && get()->inFront();
}

void NoticeCentre::outcome(qint64 started, const QString& kind, const Notices::Notice& notice)
{
    onMain([started, kind, notice] {
        NoticeCentre* centre = get();
        if (!centre)
            return;
        App* app = App::current();
        if (!quick(started)) {
            Notices::Notice n = notice;
            // The same job over again is news every time.
            if (n.stamp.isEmpty())
                n.stamp = QString::number(started > 0 ? started : now());
            centre->apply([&] { return centre->m_book.tell(n, now()); });
            return;
        }
        // What an earlier try left in the bell is answered by this one.
        settle(notice.key);
        if (notice.button.isEmpty()) {
            app->toast(kind, notice.title, notice.detail);
            return;
        }
        centre->hearToasts(app);
        centre->m_short.insert(notice.key, notice);
        app->toastAction(kind, notice.title, notice.detail, notice.button, SHORT + notice.key);
    });
}

Notices::Notice NoticeCentre::ready(const QString& instanceId, const QString& name, const QString& picture)
{
    Notices::Notice n;
    n.key = QStringLiteral("ready.") + instanceId;
    n.act = Notices::Act::See;
    n.weight = Notices::Weight::Now;
    n.title = tr("%1 is ready").arg(name);
    n.image = picture;
    n.icon = QStringLiteral("package-check");
    n.button = tr("Open");
    n.page = QStringLiteral("instance");
    n.args = { { "id", instanceId } };
    n.fold = QStringLiteral("ready");
    n.folded = tr("%1 installs are ready");
    n.until = now() + READY_FOR_MS;
    return n;
}

void NoticeCentre::publish(const QString& source, const QVariantList& all)
{
    QList<Notices::Notice> notices;
    notices.reserve(all.size());
    for (const QVariant& one : all)
        notices.append(Notices::Notice::fromMap(one.toMap()));
    apply([&] { return m_book.publish(source, notices, now()); });
}

void NoticeCentre::apply(const std::function<bool()>& change)
{
    if (change())
        touched();
}

void NoticeCentre::touched()
{
    // A message about something that is over by now goes with it: a world that closed, a knock that was answered.
    for (auto it = m_up.begin(); it != m_up.end();) {
        if (m_book.find(*it)) {
            ++it;
            continue;
        }
        const QString about = OPEN + *it;
        it = m_up.erase(it);
        if (m_note)
            m_note->takeBack(about);
        if (App::current())
            emit App::current()->toastsWithdrawn(about);
    }
    emit changed();
    if (!m_save.isActive())
        m_save.start(SAVE_MS);
    if (!m_speak.isActive())
        m_speak.start(GATHER_MS);
    const qint64 end = m_book.nextEnd();
    if (end == 0) {
        m_end.stop();
    } else {
        // A timer counts to 24 days at most; one that wakes too early looks again.
        const qint64 left = std::clamp<qint64>(end - now(), 0, 24LL * 3600 * 1000);
        m_end.start(static_cast<int>(left) + 50);
    }
}

void NoticeCentre::see()
{
    apply([this] { return m_book.see(); });
}

void NoticeCentre::unfold(const QString& fold)
{
    if (!m_open.removeOne(fold))
        m_open.append(fold);
    emit changed();
}

void NoticeCentre::putAway(const QString& key)
{
    apply([&] { return m_book.putAway(key); });
}

void NoticeCentre::putAwayAll(const QStringList& keys)
{
    apply([&] {
        bool changed = false;
        for (const QString& key : keys)
            changed |= m_book.putAway(key);
        return changed;
    });
}

void NoticeCentre::putAwayKnown()
{
    apply([this] { return m_book.putAwayKnown(); });
}

void NoticeCentre::refuse(const QString& key)
{
    const auto notice = m_book.find(key);
    if (!notice || notice->otherAction.isEmpty() || m_refused.contains(key))
        return;
    m_up.remove(key);
    if (notice->otherAction == AWAY) {
        putAway(key);
        return;
    }
    App* app = App::current();
    if (notice->otherSaid.isEmpty() || !app) {
        emit acted(notice->otherAction, key);
        return;
    }
    m_refused.insert(key, notice->otherAction);
    apply([&] { return m_book.hold(key, true); });
    hearToasts(app);
    app->toastAction(QStringLiteral("info"), notice->otherSaid, {}, tr("Undo"), UNDO + key);
    QTimer::singleShot(REFUSED_FOR_MS, this, [this, key] { sendRefusal(key); });
}

void NoticeCentre::sendRefusal(const QString& key)
{
    const QString action = m_refused.take(key);
    if (action.isEmpty())
        return;
    emit acted(action, key);
    // Whoever answers takes it out of the list. One that could not be answered comes back to be seen.
    QTimer::singleShot(REFUSED_FOR_MS, this, [this, key] {
        if (!m_refused.contains(key))
            apply([&] { return m_book.hold(key, false); });
    });
}

void NoticeCentre::perform(const Notices::Notice& notice)
{
    if (!notice.action.isEmpty())
        emit acted(notice.action, notice.key);
    // With a second answer the first one is only that: where it leads is decided by whoever hears it.
    if (!notice.page.isEmpty() && (notice.action.isEmpty() || notice.otherAction.isEmpty()) && App::current())
        emit App::current()->navigateRequested(notice.page, notice.args);
}

void NoticeCentre::look(const QString& key)
{
    const auto notice = m_book.find(key);
    if (!notice)
        return;
    if (notice->otherAction.isEmpty() || notice->page.isEmpty() || notice->act == Notices::Act::See) {
        open(key);
        return;
    }
    m_up.remove(key);
    if (App::current())
        emit App::current()->navigateRequested(notice->page, notice->args);
}

void NoticeCentre::open(const QString& key)
{
    const auto notice = m_book.find(key);
    if (!notice)
        return;
    m_up.remove(key);
    // Something to know has been known now. The rest stays until it is done.
    if (notice->act == Notices::Act::See)
        putAway(key);
    perform(*notice);
}

void NoticeCentre::greet()
{
    if (!m_speak.isActive())
        m_speak.start(GATHER_MS);
}

void NoticeCentre::speak()
{
    // Said only where somebody can hear it: without a window it waits for one.
    if (!App::current())
        return;
    if (const auto saying = m_book.say(now(), inFront())) {
        show(*saying);
        m_save.start(SAVE_MS);
    }
}

bool NoticeCentre::inFront() const
{
    // A scripted run has no desktop around its window.
    return !m_labAway && (QGuiApplication::applicationState() == Qt::ApplicationActive || App::current()->headless());
}

void NoticeCentre::show(const Notices::Saying& saying)
{
    if (!saying.key.isEmpty())
        m_up.insert(saying.key);
    if (!inFront() && !App::current()->headless()) {
        if (!m_note) {
            m_note = new DesktopNote(this);
            connect(m_note, &DesktopNote::pressed, this, [this](const QString& about) {
                if (Window::active())
                    Window::active()->raise();
                if (about.startsWith(OPEN))
                    look(about.mid(OPEN.size()));
                else
                    pressed(about);
            });
            connect(m_note, &DesktopNote::answered, this, [this](const QString& about, const QString& answer) {
                const QString key = about.mid(OPEN.size());
                // Said yes to without coming to the window, so the game stays in front.
                if (answer == YES)
                    open(key);
                else if (answer == NO)
                    refuse(key);
            });
            connect(m_note, &DesktopNote::refused, this, [this] { showHere(m_said); });
        }
        m_said = saying;
        // "Not now" first, so that a press by mistake opens nothing.
        QList<DesktopNote::Answer> answers;
        if (!saying.no.isEmpty())
            answers.append({ NO, saying.no });
        if (!saying.yes.isEmpty())
            answers.append({ YES, saying.yes });
        if (m_note->show(saying.title, saying.detail, saying.key.isEmpty() ? LIST : OPEN + saying.key, answers))
            return;
    }
    showHere(saying);
}

void NoticeCentre::hearToasts(App* app)
{
    connect(app, &App::toastActionTriggered, this, &NoticeCentre::pressed, Qt::UniqueConnection);
    connect(app, &App::toastLeft, this, &NoticeCentre::left, Qt::UniqueConnection);
}

void NoticeCentre::showHere(const Notices::Saying& saying)
{
    App* app = App::current();
    if (!app)
        return;
    const QString key = saying.key.isEmpty() ? LIST : OPEN + saying.key;
    hearToasts(app);
    if (saying.button.isEmpty())
        app->toast(saying.kind, saying.title, saying.detail);
    else
        app->toastAction(saying.kind, saying.title, saying.detail, saying.button, key);
}

void NoticeCentre::pressed(const QString& toastKey)
{
    if (toastKey == LIST)
        emit listWanted();
    else if (toastKey.startsWith(OPEN))
        open(toastKey.mid(OPEN.size()));
    else if (toastKey.startsWith(SHORT))
        perform(m_short.take(toastKey.mid(SHORT.size())));
    else if (toastKey.startsWith(UNDO)) {
        const QString key = toastKey.mid(UNDO.size());
        if (!m_refused.remove(key))
            return;
        apply([&] { return m_book.hold(key, false); });
    }
}

// A message is gone from the screen. Pressed ones were heard before that.
void NoticeCentre::left(const QString& toastKey)
{
    if (toastKey.startsWith(SHORT))
        m_short.remove(toastKey.mid(SHORT.size()));
    else if (toastKey.startsWith(UNDO))
        sendRefusal(toastKey.mid(UNDO.size()));
}

void NoticeCentre::save()
{
    // A scripted run keeps its made-up news to itself only as long as its data folder: the same file, so it is proven too.
    const bool free = m_file.ready([this](const QByteArray& data) { return m_book.fromJson(QJsonDocument::fromJson(data).object()); });
    if (!free || !m_file.write(QJsonDocument(m_book.toJson()).toJson(QJsonDocument::Compact)).isEmpty())
        m_save.start(30 * 1000);
}

void NoticeCentre::lab(const QVariantMap& command)
{
#ifdef LAUNCHER_UI_DRIVER
    if (command.contains(QStringLiteral("away")))
        m_labAway = command.value(QStringLiteral("away")).toBool();
    if (command.contains(QStringLiteral("playing"))) {
        m_book.setPlaying(command.value(QStringLiteral("playing")).toBool());
        emit holdingChanged();
        if (!m_book.playing())
            m_speak.start(GATHER_MS);
    }
#else
    Q_UNUSED(command)
#endif
}

}  // namespace Portal
