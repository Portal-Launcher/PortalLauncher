// SPDX-License-Identifier: GPL-3.0-only
#include "LaunchCheck.h"

#include <QCoreApplication>
#include <QRegularExpression>

namespace PlayFlow {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("PlayFlow", text);
}

QString gigabytes(quint64 mib)
{
    // One place after the point below ten, none above: "3.5 GB", "12 GB".
    const double gb = static_cast<double>(mib) / 1024.0;
    return gb < 10 ? QString::number(gb, 'f', 1) : QString::number(qRound(gb));
}

Stop block(const QString& what, const QString& word, const QString& title, const QString& detail, const QString& fix, const QString& fixLabel)
{
    Stop stop;
    stop.kind = Stop::Kind::Block;
    stop.what = what;
    stop.word = word;
    stop.title = title;
    stop.detail = detail;
    stop.fix = fix;
    stop.fixLabel = fixLabel;
    return stop;
}

Stop ask(const QString& what, const QString& title, const QString& detail, const QString& fix = {}, const QString& fixLabel = {})
{
    Stop stop;
    stop.kind = Stop::Kind::Ask;
    stop.what = what;
    stop.word = tr("Play");
    stop.title = title;
    stop.detail = detail;
    stop.fix = fix;
    stop.fixLabel = fixLabel;
    return stop;
}

}  // namespace

bool lowMemory(quint64 maxMemory, quint64 availableMemory)
{
    // 0 means the free memory could not be read, and then nothing is said.
    if (availableMemory == 0 || maxMemory == 0)
        return false;
    return static_cast<double>(maxMemory) * 0.7 > static_cast<double>(availableMemory);
}

Stop accountStop(const Facts& facts)
{
    if (facts.offline)
        return {};
    const QString& state = facts.account;
    if (state == QLatin1String("none"))
        return block(QStringLiteral("signIn"), tr("Sign in to play"), tr("Sign in to play"),
                     tr("Minecraft needs a Microsoft account that owns the game. Signing in takes a code from your browser."),
                     QStringLiteral("signIn"), tr("Sign in"));
    if (state == QLatin1String("expired"))
        return block(QStringLiteral("signInAgain"), tr("Sign in again"), tr("Sign in again to play"),
                     facts.accountName.isEmpty() ? tr("The sign-in ran out. Microsoft asks for it once more before the game can start.")
                                                 : tr("The sign-in for %1 ran out. Microsoft asks for it once more before the game can start.").arg(facts.accountName),
                     QStringLiteral("signInAgain"), tr("Sign in again"));
    if (state == QLatin1String("noGame"))
        return block(QStringLiteral("noGame"), tr("No game on this account"), tr("This account does not own Minecraft"),
                     facts.accountName.isEmpty() ? tr("Sign in with the Microsoft account that bought the game.")
                                                 : tr("%1 has no copy of Minecraft. Sign in with the Microsoft account that bought the game.").arg(facts.accountName),
                     QStringLiteral("signIn"), tr("Use another account"));
    return {};
}

Stop firstStop(const Facts& facts, const QSet<QString>& answered)
{
    if (facts.runningElsewhere)
        return block(QStringLiteral("running"), tr("Already running"), tr("Already running"),
                     tr("This instance was started somewhere else and has not stopped yet. Stop it first, or wait for it to close."),
                     QStringLiteral("stop"), tr("Stop it"));
    if (facts.cantLaunch)
        return block(QStringLiteral("cantLaunch"), tr("Can't start"), tr("This instance cannot start"),
                     facts.cantLaunchWhy.isEmpty() ? tr("Its version files need looking at first.") : facts.cantLaunchWhy,
                     QStringLiteral("instance"), tr("Open it"));

    if (const Stop account = accountStop(facts); !account.go())
        return account;
    if (!facts.offline && facts.account == QLatin1String("choose") && !answered.contains(QStringLiteral("chooseAccount")))
        return ask(QStringLiteral("chooseAccount"), tr("Who is playing?"),
                   tr("No account is the default, so pick the one to play with this time."));

    if (facts.javaChosenByHand && !facts.javaFound)
        return block(QStringLiteral("java"), tr("Java missing"), tr("Java is missing"),
                     facts.javaPath.isEmpty() ? tr("No Java is set for this instance, and the launcher was told not to pick one itself.")
                                              : tr("The Java this instance is set to use is not at %1 any more.").arg(facts.javaPath),
                     QStringLiteral("java"), tr("Choose Java"));

    // Before the rest: this one costs a world, the others a start.
    if (facts.modsMissing && !answered.contains(QStringLiteral("worldMods")))
        return ask(QStringLiteral("worldMods"), tr("Its mods are not on this version yet"),
                   tr("The version of this instance changed, and mods its worlds are built with did not come along. A world you open now loses what it has from them."),
                   QStringLiteral("worldMods"), tr("Bring them"));

    if (facts.filesMissing > 0 && !answered.contains(QStringLiteral("missingFiles")))
        return ask(QStringLiteral("missingFiles"), QCoreApplication::translate("PlayFlow", "%Ln files of this instance are still missing", nullptr, facts.filesMissing),
                   tr("It came back from its archive without them. A world you open now loses what it has from them."),
                   QStringLiteral("missingFiles"), tr("Look for them again"));

    if (facts.warnLowMemory && lowMemory(facts.maxMemory, facts.availableMemory) && !answered.contains(QStringLiteral("memory")))
        return ask(QStringLiteral("memory"), tr("Not enough free memory"),
                   tr("This instance may take up to %1 GB and %2 GB of %3 GB is free right now. The game can stutter or close; "
                      "closing other programs helps, or give it less.")
                       .arg(gigabytes(facts.maxMemory), gigabytes(facts.availableMemory), gigabytes(facts.totalMemory)),
                   QStringLiteral("memory"), tr("Give it less"));

    if (facts.packUpdateWaiting && facts.packUpdateOnPlay && !answered.contains(QStringLiteral("packUpdate")))
        return ask(QStringLiteral("packUpdate"), tr("A pack update is waiting"),
                   facts.packFrom.isEmpty() ? tr("Version %1 is out. Update first, or play the version you have.").arg(facts.packTo)
                                            : tr("Version %1 is out and you are on %2. Update first, or play the version you have.").arg(facts.packTo, facts.packFrom),
                   QStringLiteral("packUpdate"), tr("Update and play"));
    return {};
}

QString fixForReason(const QString& reason)
{
    static const QRegularExpression java(QStringLiteral("\\bjava\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression account(QStringLiteral("\\b(sign(ed)?[- ]?in|account|expired|reauthenticat\\w*|authenticat\\w*)\\b"),
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression memory(QStringLiteral("\\b(ram|memory)\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression files(QStringLiteral("\\b(game files?|required librar(y|ies)|assets)\\b"), QRegularExpression::CaseInsensitiveOption);
    // First: the files it names can have any of the other words in them.
    if (files.match(reason).hasMatch())
        return QStringLiteral("files");
    if (java.match(reason).hasMatch())
        return QStringLiteral("java");
    if (account.match(reason).hasMatch())
        return QStringLiteral("signInAgain");
    if (memory.match(reason).hasMatch())
        return QStringLiteral("memory");
    return {};
}

}  // namespace PlayFlow
