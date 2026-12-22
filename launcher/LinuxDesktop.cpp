// SPDX-License-Identifier: GPL-3.0-only
#include "LinuxDesktop.h"

#include <QCoreApplication>
#include <QDebug>

#ifdef WITH_QTDBUS
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#endif

#include <sched.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>

namespace LinuxDesktop {

bool canShutPagesIn()
{
    if (::geteuid() == 0)
        return false;
    const pid_t child = ::fork();
    if (child < 0)
        return false;
    if (child == 0) {
        // Ubuntu lets the first one through and then gives the program no rights inside it: the second one shows that.
        const bool works = ::unshare(CLONE_NEWUSER) == 0 && ::unshare(CLONE_NEWNET) == 0;
        ::_exit(works ? 0 : 1);
    }
    int status = 0;
    while (::waitpid(child, &status, 0) < 0) {
        if (errno != EINTR)
            return false;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

void checkFileChooser()
{
#ifdef WITH_QTDBUS
    const auto drawOwn = [](const QString& why) {
        qInfo() << "The desktop has no file chooser of its own, so Portal draws one:" << why;
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    };
    if (!qEnvironmentVariable("QT_QPA_PLATFORMTHEME").contains(QLatin1String("xdgdesktopportal")))
        return;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return drawOwn(QStringLiteral("there is no session bus"));
    auto ask = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                              QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    ask << QStringLiteral("org.freedesktop.portal.FileChooser") << QStringLiteral("version");
    auto* answer = new QDBusPendingCallWatcher(bus.asyncCall(ask, 10 * 1000), qApp);
    QObject::connect(answer, &QDBusPendingCallWatcher::finished, qApp, [drawOwn](QDBusPendingCallWatcher* call) {
        const QDBusPendingReply<QDBusVariant> reply = *call;
        if (reply.isError())
            drawOwn(reply.error().message());
        call->deleteLater();
    });
#endif
}

}  // namespace LinuxDesktop
