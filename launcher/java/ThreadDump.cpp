// SPDX-License-Identifier: GPL-3.0-only
#include "ThreadDump.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>
#include <QtConcurrentRun>

#include <utility>

#include "java/JavaUtils.h"

#ifdef Q_OS_UNIX
#include <signal.h>
#include <sys/types.h>
#endif

namespace {

// A game that hangs answers late; one that does not answer in this time will not. For the whole attempt, however
// many tools there are to ask with: a tool that cannot ask says so at once, and one that gets no answer has
// shown what the next one would get.
constexpr int kPatienceMs = 20000;

#ifdef Q_OS_WIN
const QString kExe = QStringLiteral(".exe");
#else
const QString kExe;
#endif

}  // namespace

ThreadDump::ThreadDump(QObject* parent) : QObject(parent)
{
    m_deadline.setSingleShot(true);
    m_deadline.setInterval(kPatienceMs);
    connect(&m_deadline, &QTimer::timeout, this, &ThreadDump::outOfTime);
}

ThreadDump::~ThreadDump()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(500);
    }
}

QList<ThreadDump::Way> ThreadDump::ways(const QString& java, const QStringList& otherJavas)
{
    QList<Way> out;
    QStringList seen;
    const auto add = [&out](const QString& program, const QStringList& before, const QStringList& after, bool lists) {
        if (!QFileInfo(program).isFile())
            return false;
        out.append({ program, before, after, lists });
        return true;
    };
    const QStringList threads{ QStringLiteral("Thread.print"), QStringLiteral("-l") };
    for (const QString& each : QStringList{ java } + otherJavas) {
        if (each.isEmpty())
            continue;
        // Where it really is: /usr/bin/java is a link into the Java it belongs to.
        const QFileInfo real(QFileInfo(each).canonicalFilePath());
        if (!real.isFile() || seen.contains(real.filePath()))
            continue;
        seen.append(real.filePath());
        const QString bin = real.path();
        bool any = add(bin + QStringLiteral("/jcmd") + kExe, {}, threads, true);
        any = add(bin + QStringLiteral("/jstack") + kExe, { QStringLiteral("-l") }, {}, false) || any;
        // Java 8 keeps its runtime in a folder of the JDK, with the tools one up.
        if (!any && QFileInfo(bin).dir().dirName() == QLatin1String("jre")) {
            const QString outer = QFileInfo(bin).dir().absoluteFilePath(QStringLiteral("../bin"));
            any = add(outer + QStringLiteral("/jcmd") + kExe, {}, threads, true);
            any = add(outer + QStringLiteral("/jstack") + kExe, { QStringLiteral("-l") }, {}, false) || any;
        }
        // Some runtimes leave the program out but keep the module behind it.
        if (!any && QFileInfo::exists(bin + QStringLiteral("/../lib/modules")))
            add(bin + QStringLiteral("/java") + kExe, { QStringLiteral("-m"), QStringLiteral("jdk.jcmd/sun.tools.jcmd.JCmd") }, threads,
                true);
    }
    return out;
}

qint64 ThreadDump::onlyGame(const QString& listed)
{
    qint64 found = -1;
    static const QRegularExpression game(QStringLiteral("^(\\d+)\\s+(?:\\S*/)?org\\.prismlauncher\\.EntryPoint\\b"),
                                         QRegularExpression::MultilineOption);
    for (auto matches = game.globalMatch(listed); matches.hasNext();) {
        if (found >= 0)
            return -1;
        found = matches.next().captured(1).toLongLong();
    }
    return found;
}

QStringList ThreadDump::linesOf(const QString& output)
{
    const auto start = output.indexOf(QLatin1String("Full thread dump"));
    if (start < 0)
        return {};
    QStringList lines = output.mid(start).split(QLatin1Char('\n'));
    for (QString& line : lines) {
        while (line.endsWith(QLatin1Char('\r')) || line.endsWith(QLatin1Char(' ')))
            line.chop(1);
    }
    while (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    return lines;
}

void ThreadDump::start(const Game& game)
{
    if (m_busy)
        return;
    m_busy = true;
    m_found = false;
    m_timedOut = false;
    m_game = game;
    m_pid = game.pid;
    m_deadline.start();
    const int number = ++m_run;
    if (game.inside) {
        m_found = true;
        const auto answered = [this, number](const QStringList& lines) {
            if (number != m_run || !m_busy)
                return;
            m_deadline.stop();
            m_busy = false;
            emit finished(lines);
        };
        if (!game.inside(this, answered))
            askGameItself();
        return;
    }
    QPointer<ThreadDump> self(this);
    (void)QtConcurrent::run([self, game, number] {
        QList<Way> found = ways(game.java, game.otherJavas);
        if (found.isEmpty() && game.findOthers)
            found = ways({}, game.findOthers());
        QMetaObject::invokeMethod(
            qApp,
            [self, found, number] {
                if (!self || number != self->m_run)
                    return;
                self->m_ways = found;
                self->next();
            },
            Qt::QueuedConnection);
    });
}

void ThreadDump::next()
{
    if (m_ways.isEmpty()) {
        askGameItself();
        return;
    }
    m_way = m_ways.takeFirst();
    m_found = true;
    run(m_way.before + QStringList{ QString::number(m_pid) } + m_way.after, false);
}

void ThreadDump::askGameItself()
{
    m_deadline.stop();
    m_busy = false;
    // Last, as its answer comes through the game's own output and nothing says when it is complete.
    // When the time ran out the search for tools may not have finished, so "none was found" would not be true.
    if (signalGame())
        emit askedGame();
    else
        emit failed(m_found || m_timedOut);
}

void ThreadDump::outOfTime()
{
    if (!m_busy)
        return;
    m_timedOut = true;
    // Whoever is still at it reports to nobody: the search for tools, and the tool that waits for the game.
    ++m_run;
    m_ways.clear();
    if (QProcess* process = std::exchange(m_process, nullptr)) {
        process->disconnect(this);
        if (process->state() == QProcess::NotRunning) {
            process->deleteLater();
        } else {
            // It is taken away once it has ended, so nothing here waits for that.
            connect(process, &QProcess::finished, process, &QObject::deleteLater);
            connect(process, &QProcess::errorOccurred, process, &QObject::deleteLater);
            process->kill();
        }
    }
    // Sending the signal takes no time, and Java may answer it where it left a tool waiting.
    askGameItself();
}

void ThreadDump::run(const QStringList& arguments, bool listing)
{
    auto* process = new QProcess(this);
    m_process = process;
    // Options meant for the game must not reach the tool, which is a Java program too.
    QProcessEnvironment environment = CleanEnviroment();
    for (const char* name : { "JAVA_TOOL_OPTIONS", "_JAVA_OPTIONS", "JDK_JAVA_OPTIONS" })
        environment.remove(QLatin1String(name));
    process->setProcessEnvironment(environment);
    process->setStandardInputFile(QProcess::nullDevice());
    const auto over = [this, process, listing](bool ok) {
        if (m_process != process)
            return;
        m_process = nullptr;
        const QString output = ok ? QString::fromLocal8Bit(process->readAllStandardOutput()) : QString();
        process->deleteLater();
        ended(output, listing);
    };
    connect(process, &QProcess::finished, this, [over](int, QProcess::ExitStatus status) { over(status == QProcess::NormalExit); });
    connect(process, &QProcess::errorOccurred, this, [over](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            over(false);
    });
    // How long it may take is watched over all of them together, see outOfTime().
    process->start(m_way.program, arguments);
}

void ThreadDump::ended(const QString& output, bool listing)
{
    if (listing) {
        const qint64 game = onlyGame(output);
        if (game > 0 && game != m_pid) {
            m_pid = game;
            run(m_way.before + QStringList{ QString::number(m_pid) } + m_way.after, false);
            return;
        }
        next();
        return;
    }
    const QStringList lines = linesOf(output);
    if (!lines.isEmpty()) {
        m_deadline.stop();
        m_busy = false;
        m_ways.clear();
        emit finished(lines);
        return;
    }
    // The number may be that of a wrapper around the game; jcmd knows the games by name.
    if (m_way.lists && m_pid == m_game.pid) {
        run(m_way.before + QStringList{ QStringLiteral("-l") }, true);
        return;
    }
    next();
}

bool ThreadDump::signalGame() const
{
#ifdef Q_OS_UNIX
    // Java answers this signal with a thread dump on its own output. Anything else would be ended by it.
    if (m_game.pid <= 0 || !m_game.direct)
        return false;
#ifdef Q_OS_LINUX
    if (QFileInfo(QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(m_game.pid))).fileName() != QLatin1String("java"))
        return false;
#endif
    return ::kill(static_cast<pid_t>(m_game.pid), SIGQUIT) == 0;
#else
    return false;
#endif
}
