#pragma once

#include <QFileInfo>
#include <QWidget>
#include <optional>

#include "Result.h"

namespace GuiUtil {
Result<std::optional<QString>> uploadPaste(const QString& name, const QFileInfo& filePath, QWidget* parentWidget);
Result<std::optional<QString>> uploadPaste(const QString& name, const QString& data, QWidget* parentWidget);
// Puts a log on the clipboard, without what names the person or could be signed in with. False when they stopped it;
// the clipboard is as it was then.
bool copyLog(const QString& log, QWidget* parentWidget);
QStringList browseForFiles(const QString& context,
                           const QString& caption,
                           const QString& filter,
                           const QString& defaultPath,
                           QWidget* parentWidget);
QString browseForFile(const QString& context,
                      const QString& caption,
                      const QString& filter,
                      const QString& defaultPath,
                      QWidget* parentWidget);

QString trashName();
}  // namespace GuiUtil
