// SPDX-License-Identifier: GPL-3.0-only
#include "ThemeShare.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QPointer>
// The settings keep a pointer to the engine, which needs the whole type.
#include <QQmlEngine>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrentRun>

#include "SettingsBackend.h"
#include "ShellWindow.h"
#ifdef LAUNCHER_UI_DRIVER
#include "UiDriver.h"
#endif

namespace Portal {

namespace {

// A scripted run must not open a file dialog.
bool scripted()
{
#ifdef LAUNCHER_UI_DRIVER
    return UiDriver::requested();
#else
    return false;
#endif
}

}  // namespace

ThemeShare::ThemeShare(Settings* settings, QObject* parent) : QObject(parent), m_settings(settings) {}

ThemeShare* ThemeShare::of(Window* window)
{
    if (!window || !window->settings())
        return nullptr;
    if (auto* there = window->findChild<ThemeShare*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new ThemeShare(window->settings(), window);
}

QVariantMap ThemeShare::offered() const
{
    if (!m_offered)
        return {};
    return { { QStringLiteral("name"), m_offered->name },
             { QStringLiteral("author"), m_offered->author },
             { QStringLiteral("theme"), m_offered->theme },
             { QStringLiteral("accent"), m_offered->accent },
             { QStringLiteral("scale"), m_offered->scale } };
}

void ThemeShare::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
}

void ThemeShare::chooseFile()
{
    if (scripted())
        return;
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const QString kinds = tr("Themes (*%1 *.json)").arg(PortalSettings::kThemeFileEnding);
    const QString file = QFileDialog::getOpenFileName(nullptr, tr("Choose a theme"), downloads, kinds);
    if (!file.isEmpty())
        read(file);
}

void ThemeShare::chooseFolder()
{
    if (scripted())
        return;
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const QString folder = QFileDialog::getExistingDirectory(nullptr, tr("Choose a theme folder"), downloads);
    if (!folder.isEmpty())
        read(folder);
}

void ThemeShare::read(const QString& path)
{
    // The last one asked for is the one shown, whatever order the disk answers in.
    const int reading = ++m_reading;
    setBusy(true);
    QPointer<ThemeShare> self(this);
    (void)QtConcurrent::run([self, path, reading] {
        const PortalSettings::ThemeRead result = PortalSettings::readThemeAt(path);
        QMetaObject::invokeMethod(
            qApp,
            [self, result, reading] {
                if (!self || reading != self->m_reading)
                    return;
                self->setBusy(false);
                if (!result.ok) {
                    emit self->refused(result.problem);
                    return;
                }
                self->m_offered = result.theme;
                emit self->offeredChanged();
            },
            Qt::QueuedConnection);
    });
}

void ThemeShare::forget()
{
    ++m_reading;
    setBusy(false);
    if (!m_offered)
        return;
    m_offered.reset();
    emit offeredChanged();
}

PortalSettings::SharedTheme ThemeShare::current(const QString& name, const QString& author, bool withSize) const
{
    PortalSettings::SharedTheme out;
    out.name = PortalSettings::cleanThemeName(name);
    out.author = PortalSettings::cleanThemeName(author);
    out.theme = m_settings->theme();
    out.accent = m_settings->accent();
    out.scale = withSize ? m_settings->uiScale() : 0;
    return out;
}

void ThemeShare::apply(bool withSize)
{
    if (!m_offered)
        return;
    const PortalSettings::SharedTheme theme = *m_offered;
    // The size is kept either way, so that undo puts everything back as it was.
    m_before = current({}, {}, true);
    m_settings->setTheme(theme.theme);
    m_settings->setAccent(theme.accent);
    if (withSize && theme.scale > 0)
        m_settings->setUiScale(theme.scale);
    m_offered.reset();
    emit offeredChanged();
    emit undoChanged();
    emit applied(theme.name);
}

void ThemeShare::undo()
{
    if (!m_before)
        return;
    const PortalSettings::SharedTheme before = *m_before;
    m_before.reset();
    m_settings->setTheme(before.theme);
    m_settings->setAccent(before.accent);
    if (before.scale > 0 && before.scale != m_settings->uiScale())
        m_settings->setUiScale(before.scale);
    emit undoChanged();
}

void ThemeShare::save(const QString& name, const QString& author, bool withSize)
{
    if (scripted())
        return;
    const QString start =
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(PortalSettings::themeFileName(name));
    const QString kind = tr("Portal theme (*%1)").arg(PortalSettings::kThemeFileEnding);
    QString file = QFileDialog::getSaveFileName(nullptr, tr("Save this look"), start, kind);
    if (file.isEmpty())
        return;
    if (!file.endsWith(PortalSettings::kThemeFileEnding, Qt::CaseInsensitive))
        file += PortalSettings::kThemeFileEnding;
    saveTo(file, name, author, withSize);
}

void ThemeShare::saveTo(const QString& file, const QString& name, const QString& author, bool withSize)
{
    PortalSettings::SharedTheme theme = current(name, author, withSize);
    if (theme.name.isEmpty())
        theme.name = QFileInfo(file).completeBaseName();
    const QByteArray bytes = PortalSettings::writeTheme(theme);
    setBusy(true);
    QPointer<ThemeShare> self(this);
    (void)QtConcurrent::run([self, file, bytes] {
        QSaveFile out(file);
        const bool written = out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit();
        QMetaObject::invokeMethod(
            qApp,
            [self, file, written] {
                if (!self)
                    return;
                self->setBusy(false);
                if (written)
                    emit self->saved(QDir::toNativeSeparators(file));
                else
                    emit self->refused(tr("The theme could not be saved there."));
            },
            Qt::QueuedConnection);
    });
}

}  // namespace Portal
