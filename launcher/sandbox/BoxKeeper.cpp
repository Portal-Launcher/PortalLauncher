// SPDX-License-Identifier: GPL-3.0-only
#include "BoxKeeper.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFuture>
#include <QTimer>
#include <QtConcurrent>

#include <atomic>

#include "Application.h"
#include "BuildConfig.h"
#include "GameBox.h"
#include "InstanceList.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"

namespace Sandbox::Keeper {

namespace {

constexpr int kLaterMs = 10 * 60 * 1000;

std::atomic_bool s_stop = false;
QFuture<int>& work()
{
    static QFuture<int> one;
    return one;
}

QTimer* timer()
{
    static QTimer* one = nullptr;
    if (!one) {
        one = new QTimer(qApp);
        one->setSingleShot(true);
        QObject::connect(one, &QTimer::timeout, one, [] {
            const QString data = APPLICATION->dataRoot();
            auto* instances = APPLICATION->instances();
            if (!instances || work().isRunning() || !GameBox::hasBoxes(data))
                return;
            // Until the library is read, every instance looks gone.
            if (!instances->isLoaded()) {
                lookIn(kLaterMs);
                return;
            }
            QList<GameBox::Standing> standing;
            for (int i = 0; i < instances->count(); i++) {
                BaseInstance* instance = instances->at(i);
                const auto on = instance->settings()->getSetting(QStringLiteral("Sandbox"));
                standing.append({ instance->instanceRoot(), on ? on->get().toBool() : APPLICATION->settings()->get(QStringLiteral("Sandbox")).toBool(), instance->isRunning() });
            }
            s_stop = false;
            work() = QtConcurrent::run([data, standing] {
                const int gone = GameBox::tidy(data, standing, false, s_stop);
                if (gone > 0)
                    qInfo() << "Put away" << gone << "sandboxes nobody plays in any more";
                return gone;
            });
        });
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, one, [] { makeWay(); });
    }
    return one;
}

}  // namespace

void lookIn(int ms)
{
    if (supported())
        timer()->start(ms);
}

void makeWay()
{
    if (!work().isRunning())
        return;
    s_stop = true;
    work().waitForFinished();
    if (!QCoreApplication::closingDown())
        timer()->start(kLaterMs);
}

int runForUninstaller(int argc, char* argv[])
{
    if (argc < 2 || qstrcmp(argv[1], "--take-back-sandboxes") != 0)
        return -1;
    const QCoreApplication app(argc, argv);
    QStringList folders;
    if (argc > 2) {
        folders.append(QCoreApplication::arguments().at(2));
    } else {
        const QString own = QCoreApplication::applicationDirPath();
        folders = { own, own + QStringLiteral("/UserData"), qEnvironmentVariable(QStringLiteral("%1_DATA_DIR").arg(BuildConfig.LAUNCHER_NAME.toUpper()).toLatin1().constData()),
                    qEnvironmentVariable("APPDATA") + QLatin1Char('/') + BuildConfig.LAUNCHER_NAME };
    }
    const std::atomic_bool stop = false;
    for (const QString& folder : std::as_const(folders)) {
        if (!folder.isEmpty() && GameBox::hasBoxes(folder))
            GameBox::tidy(folder, {}, true, stop);
    }
    return 0;
}

}  // namespace Sandbox::Keeper
