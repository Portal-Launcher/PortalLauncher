// SPDX-License-Identifier: GPL-3.0-only
#include "UiDriver.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QKeySequence>
#include <QPoint>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <QWidget>
#include <QApplication>
#include <QtTest/qtestkeyboard.h>
#include <QtTest/qtestmouse.h>
#include <qpa/qwindowsysteminterface.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <thread>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Portal {

namespace {

// Widgets that open during a scripted run are rendered but never put on the screen.
class WidgetGuard : public QObject {
   public:
    using QObject::QObject;

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        // Polish comes before the window is created, which is the last moment this attribute counts.
        if (event->type() == QEvent::Polish && watched->isWidgetType()) {
            auto* widget = static_cast<QWidget*>(watched);
            if (widget->isWindow() && !widget->testAttribute(Qt::WA_DontShowOnScreen)) {
                widget->setAttribute(Qt::WA_DontShowOnScreen);
                qWarning() << "UI driver: kept a widget window off the screen:" << widget->metaObject()->className();
            }
        }
        return QObject::eventFilter(watched, event);
    }
};

// Milliseconds since the operating system created this process.
qint64 processAgeMs()
{
#ifdef Q_OS_WIN
    FILETIME created{};
    FILETIME exited{};
    FILETIME kernel{};
    FILETIME user{};
    FILETIME now{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return 0;
    GetSystemTimePreciseAsFileTime(&now);
    ULARGE_INTEGER a;
    ULARGE_INTEGER b;
    a.LowPart = created.dwLowDateTime;
    a.HighPart = created.dwHighDateTime;
    b.LowPart = now.dwLowDateTime;
    b.HighPart = now.dwHighDateTime;
    return static_cast<qint64>((b.QuadPart - a.QuadPart) / 10000);  // 100 ns units
#else
    return 0;
#endif
}

std::atomic<bool> g_finished{ false };

int timeoutSeconds()
{
    bool ok = false;
    const int seconds = qEnvironmentVariable("PORTAL_UI_TIMEOUT").toInt(&ok);
    return ok && seconds > 0 ? seconds : 150;
}

void writeResultsFile(const QJsonObject& doc)
{
    QDir().mkpath(qEnvironmentVariable("PORTAL_UI_OUT"));
    QFile file(QDir(qEnvironmentVariable("PORTAL_UI_OUT")).filePath(QStringLiteral("results.json")));
    if (file.open(QIODevice::WriteOnly))
        file.write(QJsonDocument(doc).toJson());
}

}  // namespace

void UiDriver::FrameLog::begin()
{
    QMutexLocker lock(&mutex);
    stamps.clear();
    recording = true;
}

int UiDriver::FrameLog::count()
{
    QMutexLocker lock(&mutex);
    recording = false;
    return static_cast<int>(stamps.size());
}

QJsonObject UiDriver::FrameLog::end(double refreshHz)
{
    std::vector<qint64> copy;
    {
        QMutexLocker lock(&mutex);
        recording = false;
        copy = stamps;
    }
    QJsonObject out;
    if (copy.size() < 3)
        return out;

    std::vector<double> gaps;
    gaps.reserve(copy.size() - 1);
    for (size_t i = 1; i < copy.size(); i++)
        gaps.push_back(static_cast<double>(copy[i] - copy[i - 1]) / 1e6);

    std::vector<double> sorted = gaps;
    std::sort(sorted.begin(), sorted.end());
    auto pct = [&sorted](double p) { return sorted[std::min(sorted.size() - 1, static_cast<size_t>(p * static_cast<double>(sorted.size())))]; };
    double total = 0;
    for (double gap : gaps)
        total += gap;

    const double budget = 1000.0 / refreshHz;
    int late = 0;
    int over16 = 0;
    // The first few long frames and when they happened, so a stall can be matched to what was going on.
    QJsonArray slow;
    double at = 0;
    for (double gap : gaps) {
        at += gap;
        if (gap > budget * 1.5)
            late++;
        if (gap > 16.7) {
            over16++;
            if (slow.size() < 10)
                slow.append(QJsonObject{ { "atMs", std::round(at) }, { "ms", std::round(gap * 10) / 10 } });
        }
    }

    out["frames"] = static_cast<int>(gaps.size());
    out["avgMs"] = total / static_cast<double>(gaps.size());
    out["p50Ms"] = pct(0.50);
    out["p95Ms"] = pct(0.95);
    out["p99Ms"] = pct(0.99);
    out["maxMs"] = sorted.back();
    // The next one down: a single stall (a call into the system, say) is told apart from a page that keeps being slow.
    out["secondMs"] = sorted[sorted.size() - 2];
    out["fps"] = 1000.0 * static_cast<double>(gaps.size()) / total;
    out["refreshHz"] = refreshHz;
    out["lateFrames"] = late;
    out["over16ms"] = over16;
    if (!slow.isEmpty())
        out["slow"] = slow;
    return out;
}

bool UiDriver::requested()
{
    return !qEnvironmentVariable("PORTAL_UI_SCRIPT").isEmpty() && !qEnvironmentVariable("PORTAL_UI_OUT").isEmpty();
}

void UiDriver::guardWidgets(QObject* application)
{
    application->installEventFilter(new WidgetGuard(application));

    // The driver's own timeout only starts once the window has loaded. Until then a
    // dialog nobody can answer (a wizard, a message box) would hold the run forever,
    // so there is a watchdog from the very start. It lets the driver end a run
    // that is merely slow, and ends the process itself when even that did not work.
    const int seconds = timeoutSeconds();
    QTimer::singleShot((seconds + 5) * 1000, application, [] {
        if (g_finished.exchange(true))
            return;
        QJsonArray windows;
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            if (widget->isVisible() || widget->testAttribute(Qt::WA_DontShowOnScreen))
                windows.append(QString::fromLatin1(widget->metaObject()->className()) + QStringLiteral(": ") + widget->windowTitle());
        }
        writeResultsFile(QJsonObject{ { "steps", QJsonArray() },
                                      { "shell", QStringLiteral("launcher") },
                                      { "timedOut", true },
                                      { "qmlWarnings", QJsonArray{ QStringLiteral("The run did not finish in time; the window had not loaded or a dialog was waiting for an answer.") } },
                                      { "openWindows", windows } });
        std::_Exit(2);
    });
    // Should the event loop itself be stuck, a thread ends the process. A run that
    // finishes is gone long before it wakes up.
    std::thread([seconds] {
        std::this_thread::sleep_for(std::chrono::seconds(seconds + 20));
        std::_Exit(2);
    }).detach();
}

void UiDriver::finishAfterFallback(const QString& reason)
{
    if (g_finished.exchange(true))
        return;
    writeResultsFile(QJsonObject{ { "steps", QJsonArray() },
                                  { "shell", QStringLiteral("classic") },
                                  { "fellBack", reason },
                                  { "qmlWarnings", QJsonArray() } });
    // From inside the event loop, so it also works when the fall back happens before the loop has started.
    // The classic window can be holding a dialog nobody will answer, which a plain exit does not get
    // out of, so a script that is over leaves for good a moment later.
    QTimer::singleShot(0, qApp, [] { QCoreApplication::exit(3); });
    QTimer::singleShot(1500, qApp, [] { std::_Exit(3); });
}

UiDriver::UiDriver(QQmlEngine* engine, QObject* parent) : QObject(parent)
{
    m_clock.start();
    m_startedAt = processAgeMs();
    m_out = qEnvironmentVariable("PORTAL_UI_OUT");
    QDir().mkpath(m_out);

    // Anything QML complains about is a bug, so it goes into the results too.
    connect(engine, &QQmlEngine::warnings, this, [this](const QList<QQmlError>& errors) {
        for (const QQmlError& error : errors)
            m_warnings.append(error.toString());
    });

    // A script that stalls must not leave an invisible window running.
    QTimer::singleShot(timeoutSeconds() * 1000, this, [this] {
        m_warnings.append(QStringLiteral("The script did not finish in time."));
        finish(true);
    });

    QFile script(qEnvironmentVariable("PORTAL_UI_SCRIPT"));
    if (script.open(QIODevice::ReadOnly))
        m_steps = QJsonDocument::fromJson(script.readAll()).array();
    else
        m_warnings.append(QStringLiteral("The script could not be read: ") + script.fileName());
}

UiDriver::~UiDriver() = default;

qint64 UiDriver::sinceProcessStart() const
{
    return m_startedAt + m_clock.elapsed();
}

void UiDriver::attach(QQuickWindow* window)
{
    m_window = window;
    m_loadedAt = sinceProcessStart();
    m_frames.clock.start();
    connect(
        window, &QQuickWindow::frameSwapped, this,
        [this] {
            if (m_firstFrameAt < 0)
                m_firstFrameAt = sinceProcessStart();
            QMutexLocker lock(&m_frames.mutex);
            if (m_frames.recording)
                m_frames.stamps.push_back(m_frames.clock.nsecsElapsed());
        },
        Qt::DirectConnection);
}

void UiDriver::show()
{
    // Parked just inside the bottom-right corner, see-through, never focused,
    // ignoring the real mouse: the person using this PC never sees it.
    m_window->setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
    m_window->setOpacity(0.02);
    const QRect screen = QGuiApplication::primaryScreen()->geometry();
    m_window->setPosition(screen.x() + screen.width() - 2, screen.y() + screen.height() - 2);
    m_window->show();

    // Qt is told this is the focus window without asking the system to focus it.
    QTimer::singleShot(350, m_window, [this] {
        QWindowSystemInterface::handleFocusWindowChanged(m_window, Qt::ActiveWindowFocusReason);
        QCoreApplication::processEvents();
        run();
    });
}

void UiDriver::run()
{
    next();
}

QQuickItem* UiDriver::find(QQuickItem* root, const QString& name) const
{
    if (!root)
        return nullptr;
    if (root->objectName() == name && root->isVisible())
        return root;
    const auto children = root->childItems();
    for (QQuickItem* child : children) {
        if (QQuickItem* hit = find(child, name))
            return hit;
    }
    return nullptr;
}

QPoint UiDriver::target(const QJsonObject& step) const
{
    if (step.contains("object")) {
        QQuickItem* item = find(m_window->contentItem(), step["object"].toString());
        if (!item)
            return { -1, -1 };
        const double fx = step["fx"].toDouble(0.5);
        const double fy = step["fy"].toDouble(0.5);
        return item->mapToScene(QPointF(item->width() * fx, item->height() * fy)).toPoint();
    }
    return { step["x"].toInt(), step["y"].toInt() };
}

double UiDriver::refresh() const
{
    const double hz = m_window->screen() ? m_window->screen()->refreshRate() : 60.0;
    return hz > 1 ? hz : 60.0;
}

void UiDriver::next()
{
    if (m_index >= m_steps.size()) {
        finish();
        return;
    }
    const QJsonObject step = m_steps.at(m_index++).toObject();
    const QString what = step["do"].toString();
    const int settle = step["settle"].toInt(0);
    auto proceed = [this, settle] { QTimer::singleShot(settle, m_window, [this] { next(); }); };

    if (what == "wait") {
        QTimer::singleShot(step["ms"].toInt(200), m_window, [this] { next(); });
    } else if (what == "shot") {
        shot(step["name"].toString("shot"));
        proceed();
    } else if (what == "resize") {
        m_window->resize(step["w"].toInt(1280), step["h"].toInt(800));
        proceed();
    } else if (what == "call") {
        // Calls lab(command) on the QML root; the QML side decides what a command means.
        QVariant ret;
        QElapsedTimer timer;
        timer.start();
        const bool called = QMetaObject::invokeMethod(m_window, "lab", Q_RETURN_ARG(QVariant, ret), Q_ARG(QVariant, step.toVariantMap()));
        QJsonObject data{ { "ms", static_cast<double>(timer.nsecsElapsed()) / 1e6 } };
        if (!called)
            data["error"] = QStringLiteral("the window has no lab() function");
        // A command that answers with more than true (probe) has its answer recorded.
        else if (ret.isValid() && ret.typeId() != QMetaType::Bool)
            data["value"] = QJsonValue::fromVariant(ret);
        note(step, data);
        proceed();
    } else if (what == "move" || what == "click" || what == "doubleclick" || what == "rightclick") {
        const QPoint pos = target(step);
        if (pos.x() < 0) {
            note(step, { { "error", "target not found" } });
        } else if (what == "move") {
            QTest::mouseMove(m_window, pos);
        } else if (what == "click") {
            QTest::mouseMove(m_window, pos);
            QTest::mouseClick(m_window, Qt::LeftButton, {}, pos);
        } else if (what == "doubleclick") {
            QTest::mouseMove(m_window, pos);
            QTest::mouseDClick(m_window, Qt::LeftButton, {}, pos);
        } else {
            QTest::mouseMove(m_window, pos);
            QTest::mouseClick(m_window, Qt::RightButton, {}, pos);
        }
        proceed();
    } else if (what == "press" || what == "release") {
        const QPoint pos = target(step);
        if (what == "press")
            QTest::mousePress(m_window, Qt::LeftButton, {}, pos);
        else
            QTest::mouseRelease(m_window, Qt::LeftButton, {}, pos);
        proceed();
    } else if (what == "drag") {
        drag(step, proceed);
    } else if (what == "key") {
        const QKeySequence sequence(step["keys"].toString());
        if (!sequence.isEmpty())
            QTest::keySequence(m_window, sequence);
        proceed();
    } else if (what == "type") {
        const QString text = step["text"].toString();
        for (const QChar c : text)
            QTest::keyClick(m_window, c.toLatin1());
        proceed();
    } else if (what == "wheel") {
        const QPoint pos = target(step);
        QWheelEvent event(pos, m_window->mapToGlobal(pos), QPoint(), QPoint(0, step["dy"].toInt(-120)), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(m_window, &event);
        proceed();
    } else if (what == "animate") {
        animate(step, proceed);
    } else if (what == "tap") {
        // A click while frames are being forced, timed from a moment before it:
        // whatever the click makes the window do shows up as long frames.
        // `after` is how long to keep watching.
        m_frames.begin();
        m_window->update();
        auto* ticker = new QTimer(m_window);
        connect(ticker, &QTimer::timeout, m_window, [this] { m_window->update(); });
        ticker->start(1);
        QTimer::singleShot(60, m_window, [this, step, ticker, proceed] {
            const QPoint pos = target(step);
            if (pos.x() < 0) {
                note(step, { { "error", "target not found" } });
            } else {
                QTest::mouseMove(m_window, pos);
                QTest::mouseClick(m_window, Qt::LeftButton, {}, pos);
            }
            QTimer::singleShot(step["after"].toInt(1000), m_window, [this, step, ticker, proceed] {
                ticker->deleteLater();
                note(step, m_frames.end(refresh()));
                proceed();
            });
        });
    } else if (what == "idle") {
        // Frames the scene draws over `ms` with no repaint forced, which is how
        // a page that keeps animating gets caught.
        const int ms = step["ms"].toInt(1000);
        m_frames.begin();
        QTimer::singleShot(ms, m_window, [this, step, ms, proceed] {
            note(step, { { "frames", m_frames.count() }, { "ms", ms } });
            proceed();
        });
    } else if (what == "frames") {
        // Frame pacing for `ms` of whatever is already moving.
        m_frames.begin();
        m_window->update();
        auto* ticker = new QTimer(m_window);
        connect(ticker, &QTimer::timeout, m_window, [this] { m_window->update(); });
        ticker->start(1);
        QTimer::singleShot(step["ms"].toInt(1000), m_window, [this, step, ticker, proceed] {
            ticker->deleteLater();
            note(step, m_frames.end(refresh()));
            proceed();
        });
    } else {
        note(step, { { "error", "unknown step" } });
        proceed();
    }
}

void UiDriver::drag(const QJsonObject& step, const std::function<void()>& proceed)
{
    const QPoint from = target(step);
    const QPoint to = from + QPoint(step["dx"].toInt(), step["dy"].toInt());
    const int ms = step["ms"].toInt(400);
    const bool release = step["release"].toBool(true);
    QTest::mouseMove(m_window, from);
    QTest::mousePress(m_window, Qt::LeftButton, {}, from);
    auto* animation = new QVariantAnimation(m_window);
    animation->setStartValue(QPointF(from));
    animation->setEndValue(QPointF(to));
    animation->setDuration(ms);
    if (step["ease"].toBool(false))
        animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(animation, &QVariantAnimation::valueChanged, m_window, [this](const QVariant& value) { QTest::mouseMove(m_window, value.toPointF().toPoint()); });
    m_frames.begin();
    connect(animation, &QVariantAnimation::finished, m_window, [this, step, to, release, animation, proceed] {
        if (release)
            QTest::mouseRelease(m_window, Qt::LeftButton, {}, to);
        animation->deleteLater();
        // Keep measuring through the inertia that follows the release.
        QTimer::singleShot(step["after"].toInt(0), m_window, [this, step, proceed] {
            note(step, m_frames.end(refresh()));
            proceed();
        });
    });
    animation->start();
}

void UiDriver::animate(const QJsonObject& step, const std::function<void()>& proceed)
{
    QQuickItem* item = find(m_window->contentItem(), step["object"].toString());
    if (!item) {
        note(step, { { "error", "target not found" } });
        proceed();
        return;
    }
    const QByteArray property = step["property"].toString("contentY").toLatin1();
    auto* animation = new QVariantAnimation(m_window);
    animation->setStartValue(step.contains("from") ? step["from"].toDouble() : item->property(property).toDouble());
    animation->setEndValue(step["to"].toDouble());
    animation->setDuration(step["ms"].toInt(2000));
    connect(animation, &QVariantAnimation::valueChanged, item, [item, property](const QVariant& value) { item->setProperty(property, value); });
    m_frames.begin();
    connect(animation, &QVariantAnimation::finished, m_window, [this, step, animation, proceed] {
        animation->deleteLater();
        note(step, m_frames.end(refresh()));
        proceed();
    });
    animation->start();
}

void UiDriver::shot(const QString& name)
{
    const QImage image = m_window->grabWindow();
    const QString path = QDir(m_out).filePath(name + QStringLiteral(".png"));
    image.save(path);
    m_results.append(QJsonObject{ { "do", "shot" }, { "name", name }, { "file", path }, { "w", image.width() }, { "h", image.height() } });
}

void UiDriver::note(const QJsonObject& step, const QJsonObject& data)
{
    QJsonObject row = data;
    row["do"] = step["do"];
    if (step.contains("name"))
        row["name"] = step["name"];
    if (step.contains("cmd"))
        row["cmd"] = step["cmd"];
    m_results.append(row);
}

void UiDriver::finish(bool timedOut)
{
    if (g_finished.exchange(true))
        return;

    QJsonObject doc;
    doc["steps"] = m_results;
    doc["shell"] = QStringLiteral("launcher");
    // From the moment the system created the process.
    doc["startupMs"] = static_cast<double>(m_loadedAt);
    doc["firstFrameMs"] = static_cast<double>(m_firstFrameAt);
    if (timedOut)
        doc["timedOut"] = true;
    QJsonArray warnings;
    for (const QString& warning : std::as_const(m_warnings))
        warnings.append(warning);
    doc["qmlWarnings"] = warnings;
    writeResultsFile(doc);
    // The scene is gone before the process ends, but a dialog that is open would
    // keep a plain quit from returning, so a run that timed out leaves for good.
    if (timedOut)
        QTimer::singleShot(2000, [] { std::_Exit(2); });
    QCoreApplication::exit(timedOut ? 2 : 0);
}

}  // namespace Portal
