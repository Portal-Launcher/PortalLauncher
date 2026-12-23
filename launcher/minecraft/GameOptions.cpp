// SPDX-License-Identifier: GPL-3.0-only
#include "GameOptions.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

#include "GameKeys.h"
#include "minecraft/sync/SyncDisplay.h"
#include "minecraft/sync/SyncRules.h"
#include "minecraft/sync/SyncValues.h"

namespace GameOptions {

const QString GraphicsKey = QStringLiteral("preferredGraphicsBackend");

namespace {

QString words(const char* text)
{
    return QCoreApplication::translate("GameOptions", text);
}

// No options.txt comes near this; a file that does is something else.
constexpr qint64 kLargest = 4 * 1024 * 1024;
constexpr int kBackups = 10;

// A slider in the unit a person knows: the file's value is `number / factor`.
struct Scale {
    const char* key;
    double from;
    double to;
    double step;
    double factor;
    bool percent;
};

const Scale kScales[] = {
    { "renderDistance", 2, 32, 1, 1, false },
    { "simulationDistance", 5, 32, 1, 1, false },
    { "maxFps", 10, 260, 10, 1, false },
    { "guiScale", 0, 6, 1, 1, false },
    { "mipmapLevels", 0, 4, 1, 1, false },
    { "biomeBlendRadius", 0, 7, 1, 1, false },
    { "menuBackgroundBlurriness", 0, 10, 1, 1, false },
    { "entityDistanceScaling", 50, 500, 25, 100, true },
    { "gamma", 0, 100, 1, 100, true },
    { "mouseSensitivity", 0, 200, 1, 200, true },
    { "chatOpacity", 0, 100, 1, 100, true },
    { "chatScale", 0, 100, 1, 100, true },
    { "chatWidth", 0, 100, 1, 100, true },
    { "chatHeightFocused", 0, 100, 1, 100, true },
    { "chatHeightUnfocused", 0, 100, 1, 100, true },
    { "chatLineSpacing", 0, 100, 1, 100, true },
    { "textBackgroundOpacity", 0, 100, 1, 100, true },
    { "fovEffectScale", 0, 100, 1, 100, true },
    { "screenEffectScale", 0, 100, 1, 100, true },
    { "darknessEffectScale", 0, 100, 1, 100, true },
    { "damageTiltStrength", 0, 100, 1, 100, true },
    { "glintSpeed", 0, 100, 1, 100, true },
    { "glintStrength", 0, 100, 1, 100, true },
    { "panoramaScrollSpeed", 0, 100, 1, 100, true },
};

const Scale kSound = { "soundCategory_", 0, 100, 1, 100, true };

const Scale* scaleOf(const QString& key)
{
    if (key.startsWith(QLatin1String(kSound.key)))
        return &kSound;
    for (const Scale& scale : kScales) {
        if (key == QLatin1String(scale.key))
            return &scale;
    }
    return nullptr;
}

// The values the game offers for settings that are neither on or off nor a range.
struct Known {
    const char* key;
    const char* values;
};

const Known kChoices[] = {
    { "graphicsMode", "0 1 2" },
    { "particles", "0 1 2" },
    { "attackIndicator", "0 1 2" },
    { "chatVisibility", "0 1 2" },
    { "narrator", "0 1 2 3" },
    { "ao", "0 1 2" },
    { "renderClouds", "\"true\" \"fast\" \"false\"" },
    { "mainHand", "\"left\" \"right\"" },
    { "graphicsPreset", "\"fast\" \"fancy\" \"fabulous\" \"custom\"" },
    { "inactivityFpsLimit", "\"afk\" \"minimized\"" },
    { "preferredGraphicsBackend", "\"default\" \"vulkan\" \"opengl\"" },
};

bool quoted(const QString& value)
{
    return value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"'));
}

// "biomeBlendRadius" and "modmenu.open_menu" as a sentence, for settings nobody gave a name here.
QString spelled(const QString& name)
{
    static const QRegularExpression hump(QStringLiteral("([a-z0-9])([A-Z])"));
    QString out = name;
    out.replace(hump, QStringLiteral("\\1 \\2"));
    out.replace(QLatin1Char('_'), QLatin1Char(' '));
    out.replace(QLatin1Char('.'), QLatin1Char(' '));
    out = out.simplified().toLower();
    if (!out.isEmpty())
        out[0] = out.at(0).toUpper();
    return out;
}

QString titleOf(const QString& key)
{
    const QString known = Sync::friendlyKeyName(key);
    if (known != key)
        return known;
    if (Sync::isKeyBind(key)) {
        // "key_key.sodium.zoom" and "key_discordrpc.key.open": the mod's own name, without the ornament.
        QString name = key.mid(4);
        if (name.startsWith(QLatin1String("key.")))
            name.remove(0, 4);
        name.replace(QLatin1String(".key."), QLatin1String("."));
        return spelled(name);
    }
    for (const QString& prefix : { QStringLiteral("soundCategory_"), QStringLiteral("modelPart_") }) {
        if (key.startsWith(prefix))
            return spelled(key.mid(prefix.size()));
    }
    return spelled(key);
}

QString groupOf(const QString& key)
{
    if (Sync::isKeyBind(key))
        return QStringLiteral("keys");
    switch (Sync::categoryFor(Sync::Files::Options, key)) {
        case Sync::Category::Controls:
            return QStringLiteral("controls");
        case Sync::Category::Video:
            return QStringLiteral("video");
        case Sync::Category::Audio:
            return QStringLiteral("audio");
        case Sync::Category::Accessibility:
            return QStringLiteral("accessibility");
        case Sync::Category::Chat:
            return QStringLiteral("chat");
        case Sync::Category::Skin:
            return QStringLiteral("skin");
        case Sync::Category::ResourcePacks:
            return QStringLiteral("resource-packs");
        default:
            break;
    }
    // Settings sync leaves these alone because they belong to one PC; here they are like any other.
    if (key == GraphicsKey || key == QLatin1String("fullscreenResolution") || key.startsWith(QLatin1String("override")))
        return QStringLiteral("video");
    if (key == QLatin1String("soundDevice"))
        return QStringLiteral("audio");
    return QStringLiteral("other");
}

const QStringList& groupOrder()
{
    static const QStringList order = { "video", "audio", "controls", "keys", "chat", "accessibility", "skin", "resource-packs", "other" };
    return order;
}

// Notes the game keeps for itself. Changing them breaks the file or does nothing.
bool internal(const QString& key)
{
    const Sync::DenyReason reason = Sync::denyReason(Sync::Files::Options, key);
    return reason == Sync::DenyReason::DataVersion || reason == Sync::DenyReason::Session;
}

QString decimal(double number, bool whole)
{
    if (whole)
        return QString::number(std::llround(number));
    // As Java writes it: "1.0", never "1".
    QString text = QString::number(number, 'g', 12);
    if (!text.contains(QLatin1Char('.')) && !text.contains(QLatin1Char('e')))
        text += QLatin1String(".0");
    return text;
}

bool isWhole(const QString& value)
{
    return !value.contains(QLatin1Char('.')) && !value.contains(QLatin1Char('e'), Qt::CaseInsensitive);
}

QString choiceLabel(const QString& key, const QString& value)
{
    if (key == GraphicsKey) {
        if (value == QLatin1String("\"default\""))
            return words(QT_TRANSLATE_NOOP("GameOptions", "Game's choice"));
        if (value == QLatin1String("\"vulkan\""))
            return QStringLiteral("Vulkan");
        if (value == QLatin1String("\"opengl\""))
            return QStringLiteral("OpenGL");
    }
    // Older versions write these two without quotes.
    if ((key == QLatin1String("mainHand") || key == QLatin1String("renderClouds")) && !quoted(value))
        return Sync::friendlyValue(key, QLatin1Char('"') + value + QLatin1Char('"'));
    return Sync::friendlyValue(key, value);
}

QList<Choice> choicesOf(const QString& key, const QString& value)
{
    for (const Known& known : kChoices) {
        if (key != QLatin1String(known.key))
            continue;
        const QStringList values = QString::fromLatin1(known.values).split(QLatin1Char(' '));
        // Some of these were an on and off switch in other versions.
        const bool numbers = !quoted(values.first());
        bool isNumber = false;
        value.toInt(&isNumber);
        if (numbers != isNumber)
            return {};
        QList<Choice> out;
        bool held = false;
        for (const QString& listed : values) {
            const QString each = quoted(listed) && !quoted(value) ? listed.mid(1, listed.size() - 2) : listed;
            held = held || each == value;
            out.append({ each, choiceLabel(key, each) });
        }
        // Something a newer version or a mod added stays there to be kept.
        if (!held)
            out.append({ value, choiceLabel(key, value) });
        return out;
    }
    return {};
}

Option optionFor(const QString& key, const QString& value)
{
    Option option;
    option.key = key;
    option.value = value;
    option.title = titleOf(key);
    option.group = groupOf(key);
    option.shown = Sync::friendlyValue(key, value);
    option.text = quoted(value) ? value.mid(1, value.size() - 2) : value;

    if (Sync::isKeyBind(key)) {
        option.kind = Kind::Key;
        return option;
    }
    option.choices = choicesOf(key, value);
    if (!option.choices.isEmpty()) {
        option.kind = Kind::Choice;
        option.shown = choiceLabel(key, value);
        return option;
    }
    if (value == QLatin1String("true") || value == QLatin1String("false")) {
        option.kind = Kind::Toggle;
        return option;
    }
    bool isNumber = false;
    const double number = value.toDouble(&isNumber);
    if (isNumber && std::isfinite(number)) {
        option.kind = Kind::Number;
        option.number = number;
        if (key == QLatin1String("fov") && Sync::fovDegrees(value) >= 0) {
            option.kind = Kind::Slider;
            option.number = std::round(Sync::fovDegrees(value) * 100) / 100;
            option.from = std::min(30.0, option.number);
            option.to = std::max(110.0, option.number);
        } else if (const Scale* scale = scaleOf(key)) {
            option.kind = Kind::Slider;
            option.number = std::round(number * scale->factor * 100) / 100;
            // Mods reach further than the game does; what is set stays within the ends.
            option.from = std::min(scale->from, option.number);
            option.to = std::max(scale->to, option.number);
            option.step = scale->step;
            option.shown = sliderWords(option, option.number);
        }
        return option;
    }
    if (value.startsWith(QLatin1Char('[')) && value.endsWith(QLatin1Char(']')))
        option.kind = Kind::List;
    return option;
}

bool put(const QString& path, const QByteArray& bytes)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

bool keepCopy(const QString& folder, const QByteArray& bytes)
{
    QDir dir(folder);
    if (!dir.mkpath(QStringLiteral(".")))
        return false;
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HHmmss-zzz"));
    QString name = QStringLiteral("options-%1.txt").arg(stamp);
    for (int i = 2; dir.exists(name); i++)
        name = QStringLiteral("options-%1-%2.txt").arg(stamp).arg(i);
    if (!put(dir.filePath(name), bytes))
        return false;
    QStringList all = dir.entryList({ QStringLiteral("options-*.txt") }, QDir::Files, QDir::Name);
    while (all.size() > kBackups)
        dir.remove(all.takeFirst());
    return true;
}

}  // namespace

QList<Option> options(const Sync::OptionsDocument& file)
{
    QMap<int, QList<Option>> byGroup;
    QHash<QString, QStringList> bound;
    // The debug keys are pressed together with F3 and share their letters on purpose.
    const auto debug = [](const QString& key) { return key.startsWith(QLatin1String("key_key.debug.")); };
    for (const QString& key : file.keys()) {
        if (internal(key))
            continue;
        const Option option = optionFor(key, file.value(key));
        if (option.kind == Kind::Key && !debug(key) && option.value != unbound(false) && option.value != unbound(true))
            bound[option.value].append(key);
        byGroup[static_cast<int>(groupOrder().indexOf(option.group))].append(option);
    }
    QList<Option> out;
    for (const QList<Option>& group : std::as_const(byGroup)) {
        for (Option option : group) {
            if (option.kind == Kind::Key && !debug(option.key)) {
                for (const QString& other : bound.value(option.value)) {
                    if (other != option.key)
                        option.clashes.append(titleOf(other));
                }
            }
            out.append(option);
        }
    }
    return out;
}

QString groupTitle(const QString& group)
{
    if (group == QLatin1String("video"))
        return words(QT_TRANSLATE_NOOP("GameOptions", "Video"));
    if (group == QLatin1String("audio"))
        return words(QT_TRANSLATE_NOOP("GameOptions", "Sound"));
    if (group == QLatin1String("controls"))
        return words(QT_TRANSLATE_NOOP("GameOptions", "Controls"));
    if (group == QLatin1String("keys"))
        return words(QT_TRANSLATE_NOOP("GameOptions", "Key bindings"));
    if (group == QLatin1String("chat"))
        return words(QT_TRANSLATE_NOOP("GameOptions", "Chat and multiplayer"));
    if (group == QLatin1String("accessibility"))
        return words(QT_TRANSLATE_NOOP("GameOptions", "Language and accessibility"));
    if (group == QLatin1String("skin"))
        return words(QT_TRANSLATE_NOOP("GameOptions", "Skin"));
    if (group == QLatin1String("resource-packs"))
        return words(QT_TRANSLATE_NOOP("GameOptions", "Resource packs"));
    return words(QT_TRANSLATE_NOOP("GameOptions", "Everything else"));
}

bool withinReach(const QString& key, const QString& value)
{
    const Scale* scale = key == QLatin1String("guiScale") ? nullptr : scaleOf(key);
    bool isNumber = false;
    const double number = value.toDouble(&isNumber);
    if (!scale || !isNumber || !std::isfinite(number))
        return true;
    // A little room for what a share of 100 loses on its way through a decimal.
    constexpr double kRoom = 0.001;
    const double shown = number * scale->factor;
    return shown >= scale->from - kRoom && shown <= scale->to + kRoom;
}

Value valueFor(const Option& option, const QString& input)
{
    const QString text = input.trimmed();
    switch (option.kind) {
        case Kind::Toggle:
            if (text == QLatin1String("true") || text == QLatin1String("false"))
                return { text, {} };
            return { {}, words(QT_TRANSLATE_NOOP("GameOptions", "This is either on or off.")) };
        case Kind::Choice:
            for (const Choice& choice : option.choices) {
                if (choice.value == text)
                    return { text, {} };
            }
            return { {}, words(QT_TRANSLATE_NOOP("GameOptions", "The game does not offer that.")) };
        case Kind::Key: {
            static const QRegularExpression named(
                QStringLiteral("^(?:key\\.(?:keyboard|mouse)\\.[a-z0-9.]+|scancode\\.\\d+)(?::[A-Z_]+(?:,[A-Z_]+)*)?$"));
            static const QRegularExpression numbered(QStringLiteral("^-?\\d{1,3}(?::[A-Z_]+(?:,[A-Z_]+)*)?$"));
            // Two ways to write a key, and a game only reads its own.
            if ((isLegacyKey(option.value) ? numbered : named).match(text).hasMatch())
                return { text, {} };
            return { {}, words(QT_TRANSLATE_NOOP("GameOptions", "Minecraft does not know this key.")) };
        }
        case Kind::Slider: {
            bool ok = false;
            const double number = text.toDouble(&ok);
            if (!ok || !std::isfinite(number) || number < option.from || number > option.to)
                return { {}, words(QT_TRANSLATE_NOOP("GameOptions", "Choose between %1 and %2.")).arg(option.from).arg(option.to) };
            if (option.key == QLatin1String("fov")) {
                // Either a share of the way from 70 degrees, or plain degrees.
                const bool degrees = std::abs(option.value.toDouble()) > 2;
                return { degrees ? decimal(number, isWhole(option.value)) : decimal((number - 70) / 40, false), {} };
            }
            const Scale* scale = scaleOf(option.key);
            return { decimal(number / (scale ? scale->factor : 1), isWhole(option.value) && (!scale || !scale->percent)), {} };
        }
        case Kind::Number: {
            bool ok = false;
            // A comma is how half the world writes a decimal.
            const double number = QString(text).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
            if (!ok || !std::isfinite(number) || std::abs(number) > 1e9)
                return { {}, words(QT_TRANSLATE_NOOP("GameOptions", "This has to be a number.")) };
            const bool whole = isWhole(option.value);
            if (whole && number != std::round(number))
                return { {}, words(QT_TRANSLATE_NOOP("GameOptions", "This has to be a whole number.")) };
            return { decimal(number, whole), {} };
        }
        case Kind::List:
            if (!QJsonDocument::fromJson(text.toUtf8()).isArray() || text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\r')))
                return { {}, words(QT_TRANSLATE_NOOP("GameOptions", "This has to be a list in square brackets, with every name in quotes.")) };
            return { text, {} };
        case Kind::Text:
            break;
    }
    for (const QChar c : input) {
        if (c.category() == QChar::Other_Control)
            return { {}, words(QT_TRANSLATE_NOOP("GameOptions", "This has to fit on one line.")) };
    }
    if (input.size() > 4096)
        return { {}, words(QT_TRANSLATE_NOOP("GameOptions", "This is too long.")) };
    if (!quoted(option.value))
        return { input, {} };
    if (input.contains(QLatin1Char('"')) || input.contains(QLatin1Char('\\')))
        return { {}, words(QT_TRANSLATE_NOOP("GameOptions", "Quotes and backslashes cannot be used here.")) };
    return { QLatin1Char('"') + input + QLatin1Char('"'), {} };
}

QString sliderWords(const Option& option, double number)
{
    const Scale* scale = scaleOf(option.key);
    if (option.key == QLatin1String("renderDistance") || option.key == QLatin1String("simulationDistance"))
        return words(QT_TRANSLATE_NOOP("GameOptions", "%1 chunks")).arg(number);
    if (option.key == QLatin1String("maxFps") && number < 260)
        return words(QT_TRANSLATE_NOOP("GameOptions", "%1 fps")).arg(number);
    // Moody, Bright, Auto and Unlimited: the ends of these have names.
    if (option.key == QLatin1String("gamma"))
        return Sync::friendlyValue(option.key, QString::number(number / 100));
    if (option.key == QLatin1String("guiScale") || option.key == QLatin1String("maxFps"))
        return Sync::friendlyValue(option.key, QString::number(number));
    return scale && scale->percent ? QStringLiteral("%1%").arg(std::llround(number)) : QString::number(number);
}

QString keyFor(int key, bool keypad, quint32 scanCode, ScanCodes codes, bool legacy)
{
    int code = 0;
    // Windows sends the same number for these two; Qt already told them apart.
    if (key == Qt::Key_Pause || key == Qt::Key_NumLock)
        code = key == Qt::Key_Pause ? 197 : 69;
    else if (codes == ScanCodes::Windows && scanCode != 0)
        code = static_cast<int>(scanCode & 0x7f) | ((scanCode & 0x100) ? 0x80 : 0);
    else if (codes == ScanCodes::Evdev && scanCode > 8)
        code = GameKeys::fromEvdev(static_cast<int>(scanCode) - 8);
    const GameKeys::Key* found = code != 0 ? GameKeys::byCode(code) : nullptr;
    // Without a number (macOS, a remote desktop), by what is printed on the key.
    if (!found)
        found = GameKeys::byQtKey(key, keypad);
    if (!found)
        return {};
    return legacy ? QString::number(found->code) : QStringLiteral("key.keyboard.") + QLatin1String(found->name);
}

QString mouseFor(int button, bool legacy)
{
    static const QList<std::pair<int, QString>> buttons = { { Qt::LeftButton, QStringLiteral("left") },
                                                            { Qt::RightButton, QStringLiteral("right") },
                                                            { Qt::MiddleButton, QStringLiteral("middle") },
                                                            { Qt::BackButton, QStringLiteral("4") },
                                                            { Qt::ForwardButton, QStringLiteral("5") } };
    for (int i = 0; i < buttons.size(); i++) {
        if (buttons.at(i).first == button)
            return legacy ? QString::number(i - 100) : QStringLiteral("key.mouse.") + buttons.at(i).second;
    }
    return {};
}

QString unbound(bool legacy)
{
    return legacy ? QStringLiteral("0") : QStringLiteral("key.keyboard.unknown");
}

bool isLegacyKey(const QString& value)
{
    bool number = false;
    // Forge adds what is held down with it: "33:CONTROL".
    value.section(QLatin1Char(':'), 0, 0).trimmed().toInt(&number);
    return number;
}

bool offersGraphicsChoice(const QString& minecraftVersion)
{
    // "26.2", "26.2.1", "26.2-snapshot-1". Older ids ("1.21.11", "25w14a") never have a year in front of a dot.
    static const QRegularExpression id(QStringLiteral("^(\\d{2})\\.(\\d+)(?:[.\\- ]|$)"));
    const auto match = id.match(minecraftVersion.trimmed());
    if (!match.hasMatch())
        return false;
    const int year = match.captured(1).toInt();
    return year > 26 || (year == 26 && match.captured(2).toInt() >= 2);
}

Contents read(const QString& path)
{
    Contents out;
    QFile file(path);
    if (!file.exists())
        return out;
    out.state = Contents::State::Unreadable;
    if (file.size() > kLargest || !file.open(QIODevice::ReadOnly))
        return out;
    out.bytes = file.readAll();
    if (file.error() == QFileDevice::NoError)
        out.state = Contents::State::Ready;
    return out;
}

Saved write(const QString& path, const QMap<QString, QString>& values, const QString& backups)
{
    Saved out;
    const Contents now = read(path);
    if (now.state != Contents::State::Ready) {
        out.problem = now.state == Contents::State::Missing ? words(QT_TRANSLATE_NOOP("GameOptions", "options.txt is no longer there."))
            : words(QT_TRANSLATE_NOOP("GameOptions", "options.txt could not be read."));
        return out;
    }
    auto document = Sync::OptionsDocument::parse(now.bytes, Sync::OptionsDocument::Syntax::ColonLines);
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (!document.setValue(it.key(), it.value())) {
            out.problem = words(QT_TRANSLATE_NOOP("GameOptions", "%1 is no longer in options.txt.")).arg(titleOf(it.key()));
            return out;
        }
    }
    out.before = now.bytes;
    out.after = document.toBytes();
    if (out.after == out.before) {
        out.ok = true;
        return out;
    }
    if (!backups.isEmpty() && !keepCopy(backups, now.bytes)) {
        out.problem = words(QT_TRANSLATE_NOOP("GameOptions", "Nothing was changed, because the copy to go back to could not be made."));
        return out;
    }
    out.ok = put(path, out.after);
    if (!out.ok)
        out.problem = words(QT_TRANSLATE_NOOP("GameOptions", "options.txt could not be written."));
    return out;
}

Saved takeBack(const QString& path, const Saved& saved)
{
    Saved out;
    const Contents now = read(path);
    if (now.state != Contents::State::Ready || now.bytes != saved.after) {
        out.problem = words(QT_TRANSLATE_NOOP("GameOptions", "options.txt has changed since, so it was left as it is."));
        return out;
    }
    out.before = saved.after;
    out.after = saved.before;
    out.ok = put(path, out.after);
    if (!out.ok)
        out.problem = words(QT_TRANSLATE_NOOP("GameOptions", "options.txt could not be written."));
    return out;
}

}  // namespace GameOptions
