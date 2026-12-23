// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QCoreApplication>
#include <QString>
#include <QStringList>

// A crash written up for people who can help: a forum, a Discord, a mod's issue page. Markdown plain enough to read well
// where it is not rendered.
namespace CrashPost {

struct Facts {
    QString name;
    // How far the game got (RunStage) and after how many seconds it went; -1 when nobody knows.
    int stage = 0;
    int seconds = -1;
    QString what;
    // The mod it leads to, and whether the log or a search says it was this one.
    QString mod;
    QString modVersion;
    bool sure = false;
    QString minecraft;
    QString loader;  // "Fabric 0.16.9", empty for none
    QString java;
    int memoryMb = 0;
    int mods = 0;
    QString portal;
    QString system;
    QStringList changed;
    // What did not help, and what is being tried.
    QStringList tried;
    QString link;
};

QString write(const Facts& facts);

struct Words {
    Q_DECLARE_TR_FUNCTIONS(CrashPost)
};

}  // namespace CrashPost
