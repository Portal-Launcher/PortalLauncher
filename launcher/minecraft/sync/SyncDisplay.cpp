// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/sync/SyncDisplay.h"

#include <QCoreApplication>
#include <QHash>
#include <QObject>

#include <cmath>

#include "minecraft/sync/SyncRules.h"
#include "minecraft/sync/SyncValues.h"

namespace Sync {

namespace {

struct Label {
    const char* key;
    const char* text;
};

QString translated(const char* text)
{
    return QCoreApplication::translate("Sync::Display", text);
}

// Titles follow the game's own settings screens where they have one.
const Label kOptionTitles[] = {
    { "fov", QT_TRANSLATE_NOOP("Sync::Display", "FOV") },
    { "gamma", QT_TRANSLATE_NOOP("Sync::Display", "Brightness") },
    { "renderDistance", QT_TRANSLATE_NOOP("Sync::Display", "Render distance") },
    { "simulationDistance", QT_TRANSLATE_NOOP("Sync::Display", "Simulation distance") },
    { "entityDistanceScaling", QT_TRANSLATE_NOOP("Sync::Display", "Entity distance") },
    { "guiScale", QT_TRANSLATE_NOOP("Sync::Display", "GUI scale") },
    { "maxFps", QT_TRANSLATE_NOOP("Sync::Display", "Max framerate") },
    { "enableVsync", QT_TRANSLATE_NOOP("Sync::Display", "VSync") },
    { "fullscreen", QT_TRANSLATE_NOOP("Sync::Display", "Fullscreen") },
    { "graphicsMode", QT_TRANSLATE_NOOP("Sync::Display", "Graphics") },
    { "graphicsPreset", QT_TRANSLATE_NOOP("Sync::Display", "Graphics preset") },
    { "fancyGraphics", QT_TRANSLATE_NOOP("Sync::Display", "Fancy graphics") },
    { "ao", QT_TRANSLATE_NOOP("Sync::Display", "Smooth lighting") },
    { "renderClouds", QT_TRANSLATE_NOOP("Sync::Display", "Clouds") },
    { "cloudRange", QT_TRANSLATE_NOOP("Sync::Display", "Cloud range") },
    { "particles", QT_TRANSLATE_NOOP("Sync::Display", "Particles") },
    { "mipmapLevels", QT_TRANSLATE_NOOP("Sync::Display", "Mipmap levels") },
    { "entityShadows", QT_TRANSLATE_NOOP("Sync::Display", "Entity shadows") },
    { "bobView", QT_TRANSLATE_NOOP("Sync::Display", "View bobbing") },
    { "attackIndicator", QT_TRANSLATE_NOOP("Sync::Display", "Attack indicator") },
    { "biomeBlendRadius", QT_TRANSLATE_NOOP("Sync::Display", "Biome blend") },
    { "mouseSensitivity", QT_TRANSLATE_NOOP("Sync::Display", "Mouse sensitivity") },
    { "mouseWheelSensitivity", QT_TRANSLATE_NOOP("Sync::Display", "Scroll sensitivity") },
    { "invertYMouse", QT_TRANSLATE_NOOP("Sync::Display", "Invert mouse") },
    { "rawMouseInput", QT_TRANSLATE_NOOP("Sync::Display", "Raw input") },
    { "touchscreen", QT_TRANSLATE_NOOP("Sync::Display", "Touchscreen mode") },
    { "autoJump", QT_TRANSLATE_NOOP("Sync::Display", "Auto-jump") },
    { "toggleCrouch", QT_TRANSLATE_NOOP("Sync::Display", "Toggle sneak") },
    { "toggleSprint", QT_TRANSLATE_NOOP("Sync::Display", "Toggle sprint") },
    { "toggleAttack", QT_TRANSLATE_NOOP("Sync::Display", "Toggle attack") },
    { "toggleUse", QT_TRANSLATE_NOOP("Sync::Display", "Toggle use") },
    { "discrete_mouse_scroll", QT_TRANSLATE_NOOP("Sync::Display", "Discrete scrolling") },
    { "directionalAudio", QT_TRANSLATE_NOOP("Sync::Display", "Directional audio") },
    { "lang", QT_TRANSLATE_NOOP("Sync::Display", "Language") },
    { "narrator", QT_TRANSLATE_NOOP("Sync::Display", "Narrator") },
    { "showSubtitles", QT_TRANSLATE_NOOP("Sync::Display", "Subtitles") },
    { "highContrast", QT_TRANSLATE_NOOP("Sync::Display", "High contrast") },
    { "forceUnicodeFont", QT_TRANSLATE_NOOP("Sync::Display", "Force Unicode font") },
    { "textBackgroundOpacity", QT_TRANSLATE_NOOP("Sync::Display", "Text background opacity") },
    { "fovEffectScale", QT_TRANSLATE_NOOP("Sync::Display", "FOV effects") },
    { "screenEffectScale", QT_TRANSLATE_NOOP("Sync::Display", "Distortion effects") },
    { "damageTiltStrength", QT_TRANSLATE_NOOP("Sync::Display", "Damage tilt") },
    { "chatVisibility", QT_TRANSLATE_NOOP("Sync::Display", "Chat") },
    { "chatColors", QT_TRANSLATE_NOOP("Sync::Display", "Chat colors") },
    { "chatLinks", QT_TRANSLATE_NOOP("Sync::Display", "Web links") },
    { "chatOpacity", QT_TRANSLATE_NOOP("Sync::Display", "Chat opacity") },
    { "chatScale", QT_TRANSLATE_NOOP("Sync::Display", "Chat text size") },
    { "chatWidth", QT_TRANSLATE_NOOP("Sync::Display", "Chat width") },
    { "autoSuggestions", QT_TRANSLATE_NOOP("Sync::Display", "Command suggestions") },
    { "reducedDebugInfo", QT_TRANSLATE_NOOP("Sync::Display", "Reduced debug info") },
    { "mainHand", QT_TRANSLATE_NOOP("Sync::Display", "Main hand") },
    { "resourcePacks", QT_TRANSLATE_NOOP("Sync::Display", "Resource packs") },
    { "pauseOnLostFocus", QT_TRANSLATE_NOOP("Sync::Display", "Pause on lost focus") },
    { "advancedItemTooltips", QT_TRANSLATE_NOOP("Sync::Display", "Advanced tooltips") },
    { "enableShaders", QT_TRANSLATE_NOOP("Sync::Display", "Shaders") },
    { "shaderPack", QT_TRANSLATE_NOOP("Sync::Display", "Shader pack") },
    { "maxShadowRenderDistance", QT_TRANSLATE_NOOP("Sync::Display", "Shadow distance") },
};

const Label kSoundTitles[] = {
    { "master", QT_TRANSLATE_NOOP("Sync::Display", "Master volume") },
    { "music", QT_TRANSLATE_NOOP("Sync::Display", "Music volume") },
    { "record", QT_TRANSLATE_NOOP("Sync::Display", "Jukebox and note blocks volume") },
    { "weather", QT_TRANSLATE_NOOP("Sync::Display", "Weather volume") },
    { "block", QT_TRANSLATE_NOOP("Sync::Display", "Blocks volume") },
    { "hostile", QT_TRANSLATE_NOOP("Sync::Display", "Hostile creatures volume") },
    { "neutral", QT_TRANSLATE_NOOP("Sync::Display", "Friendly creatures volume") },
    { "player", QT_TRANSLATE_NOOP("Sync::Display", "Players volume") },
    { "ambient", QT_TRANSLATE_NOOP("Sync::Display", "Ambient volume") },
    { "voice", QT_TRANSLATE_NOOP("Sync::Display", "Voice volume") },
    { "ui", QT_TRANSLATE_NOOP("Sync::Display", "Interface volume") },
};

const Label kSkinTitles[] = {
    { "cape", QT_TRANSLATE_NOOP("Sync::Display", "Cape") },
    { "jacket", QT_TRANSLATE_NOOP("Sync::Display", "Jacket layer") },
    { "left_sleeve", QT_TRANSLATE_NOOP("Sync::Display", "Left sleeve layer") },
    { "right_sleeve", QT_TRANSLATE_NOOP("Sync::Display", "Right sleeve layer") },
    { "left_pants_leg", QT_TRANSLATE_NOOP("Sync::Display", "Left pants layer") },
    { "right_pants_leg", QT_TRANSLATE_NOOP("Sync::Display", "Right pants layer") },
    { "hat", QT_TRANSLATE_NOOP("Sync::Display", "Hat layer") },
};

// the game's names for its key binds, without the "key_key." in front
const Label kBindTitles[] = {
    { "attack", QT_TRANSLATE_NOOP("Sync::Display", "Attack/Destroy") },
    { "use", QT_TRANSLATE_NOOP("Sync::Display", "Use Item/Place Block") },
    { "forward", QT_TRANSLATE_NOOP("Sync::Display", "Walk Forwards") },
    { "left", QT_TRANSLATE_NOOP("Sync::Display", "Strafe Left") },
    { "back", QT_TRANSLATE_NOOP("Sync::Display", "Walk Backwards") },
    { "right", QT_TRANSLATE_NOOP("Sync::Display", "Strafe Right") },
    { "jump", QT_TRANSLATE_NOOP("Sync::Display", "Jump") },
    { "sneak", QT_TRANSLATE_NOOP("Sync::Display", "Sneak") },
    { "sprint", QT_TRANSLATE_NOOP("Sync::Display", "Sprint") },
    { "drop", QT_TRANSLATE_NOOP("Sync::Display", "Drop Selected Item") },
    { "inventory", QT_TRANSLATE_NOOP("Sync::Display", "Open/Close Inventory") },
    { "chat", QT_TRANSLATE_NOOP("Sync::Display", "Open Chat") },
    { "playerlist", QT_TRANSLATE_NOOP("Sync::Display", "List Players") },
    { "pickItem", QT_TRANSLATE_NOOP("Sync::Display", "Pick Block") },
    { "command", QT_TRANSLATE_NOOP("Sync::Display", "Open Command") },
    { "socialInteractions", QT_TRANSLATE_NOOP("Sync::Display", "Social Interactions Screen") },
    { "screenshot", QT_TRANSLATE_NOOP("Sync::Display", "Take Screenshot") },
    { "togglePerspective", QT_TRANSLATE_NOOP("Sync::Display", "Toggle Perspective") },
    { "smoothCamera", QT_TRANSLATE_NOOP("Sync::Display", "Toggle Cinematic Camera") },
    { "fullscreen", QT_TRANSLATE_NOOP("Sync::Display", "Toggle Fullscreen") },
    { "spectatorOutlines", QT_TRANSLATE_NOOP("Sync::Display", "Spectator Outlines") },
    { "swapOffhand", QT_TRANSLATE_NOOP("Sync::Display", "Swap Item With Offhand") },
    { "swapHands", QT_TRANSLATE_NOOP("Sync::Display", "Swap Item With Offhand") },
    { "saveToolbarActivator", QT_TRANSLATE_NOOP("Sync::Display", "Save Hotbar Activator") },
    { "loadToolbarActivator", QT_TRANSLATE_NOOP("Sync::Display", "Load Hotbar Activator") },
    { "advancements", QT_TRANSLATE_NOOP("Sync::Display", "Advancements") },
};

const char* find(const Label* table, size_t count, const QString& key)
{
    for (size_t i = 0; i < count; ++i) {
        if (key == QLatin1String(table[i].key))
            return table[i].text;
    }
    return nullptr;
}

template <size_t N>
const char* find(const Label (&table)[N], const QString& key)
{
    return find(table, N, key);
}

// lowercase words joined by dots to Title Case words: "page.up" -> "Page Up"
QString titleCase(const QString& dotted)
{
    QStringList parts = dotted.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    for (QString& part : parts)
        part[0] = part.at(0).toUpper();
    return parts.join(QLatin1Char(' '));
}

struct NamedKey {
    const char* id;
    const char* name;
};

const NamedKey kNamedKeys[] = {
    { "left.shift", QT_TRANSLATE_NOOP("Sync::Display", "Left Shift") },
    { "right.shift", QT_TRANSLATE_NOOP("Sync::Display", "Right Shift") },
    { "left.control", QT_TRANSLATE_NOOP("Sync::Display", "Left Ctrl") },
    { "right.control", QT_TRANSLATE_NOOP("Sync::Display", "Right Ctrl") },
    { "left.alt", QT_TRANSLATE_NOOP("Sync::Display", "Left Alt") },
    { "right.alt", QT_TRANSLATE_NOOP("Sync::Display", "Right Alt") },
    { "left.win", QT_TRANSLATE_NOOP("Sync::Display", "Left Windows") },
    { "right.win", QT_TRANSLATE_NOOP("Sync::Display", "Right Windows") },
    { "grave.accent", "`" },
    { "minus", "-" },
    { "equal", "=" },
    { "left.bracket", "[" },
    { "right.bracket", "]" },
    { "backslash", "\\" },
    { "semicolon", ";" },
    { "apostrophe", "'" },
    { "comma", "," },
    { "period", "." },
    { "slash", "/" },
    { "keypad.add", QT_TRANSLATE_NOOP("Sync::Display", "Keypad +") },
    { "keypad.subtract", QT_TRANSLATE_NOOP("Sync::Display", "Keypad -") },
    { "keypad.multiply", QT_TRANSLATE_NOOP("Sync::Display", "Keypad *") },
    { "keypad.divide", QT_TRANSLATE_NOOP("Sync::Display", "Keypad /") },
    { "keypad.decimal", QT_TRANSLATE_NOOP("Sync::Display", "Keypad .") },
    { "keypad.equal", QT_TRANSLATE_NOOP("Sync::Display", "Keypad =") },
};

// LWJGL 2 key codes, which are what options.txt holds up to 1.12
struct LegacyKey {
    int code;
    const char* name;
};

const LegacyKey kLegacyKeys[] = {
    { 1, QT_TRANSLATE_NOOP("Sync::Display", "Escape") },
    { 2, "1" },
    { 3, "2" },
    { 4, "3" },
    { 5, "4" },
    { 6, "5" },
    { 7, "6" },
    { 8, "7" },
    { 9, "8" },
    { 10, "9" },
    { 11, "0" },
    { 12, "-" },
    { 13, "=" },
    { 14, QT_TRANSLATE_NOOP("Sync::Display", "Backspace") },
    { 15, QT_TRANSLATE_NOOP("Sync::Display", "Tab") },
    { 16, "Q" },
    { 17, "W" },
    { 18, "E" },
    { 19, "R" },
    { 20, "T" },
    { 21, "Y" },
    { 22, "U" },
    { 23, "I" },
    { 24, "O" },
    { 25, "P" },
    { 26, "[" },
    { 27, "]" },
    { 28, QT_TRANSLATE_NOOP("Sync::Display", "Enter") },
    { 29, QT_TRANSLATE_NOOP("Sync::Display", "Left Ctrl") },
    { 30, "A" },
    { 31, "S" },
    { 32, "D" },
    { 33, "F" },
    { 34, "G" },
    { 35, "H" },
    { 36, "J" },
    { 37, "K" },
    { 38, "L" },
    { 39, ";" },
    { 40, "'" },
    { 41, "`" },
    { 42, QT_TRANSLATE_NOOP("Sync::Display", "Left Shift") },
    { 43, "\\" },
    { 44, "Z" },
    { 45, "X" },
    { 46, "C" },
    { 47, "V" },
    { 48, "B" },
    { 49, "N" },
    { 50, "M" },
    { 51, "," },
    { 52, "." },
    { 53, "/" },
    { 54, QT_TRANSLATE_NOOP("Sync::Display", "Right Shift") },
    { 55, QT_TRANSLATE_NOOP("Sync::Display", "Keypad *") },
    { 56, QT_TRANSLATE_NOOP("Sync::Display", "Left Alt") },
    { 57, QT_TRANSLATE_NOOP("Sync::Display", "Space") },
    { 58, QT_TRANSLATE_NOOP("Sync::Display", "Caps Lock") },
    { 59, "F1" },
    { 60, "F2" },
    { 61, "F3" },
    { 62, "F4" },
    { 63, "F5" },
    { 64, "F6" },
    { 65, "F7" },
    { 66, "F8" },
    { 67, "F9" },
    { 68, "F10" },
    { 69, QT_TRANSLATE_NOOP("Sync::Display", "Num Lock") },
    { 70, QT_TRANSLATE_NOOP("Sync::Display", "Scroll Lock") },
    { 71, QT_TRANSLATE_NOOP("Sync::Display", "Keypad 7") },
    { 72, QT_TRANSLATE_NOOP("Sync::Display", "Keypad 8") },
    { 73, QT_TRANSLATE_NOOP("Sync::Display", "Keypad 9") },
    { 74, QT_TRANSLATE_NOOP("Sync::Display", "Keypad -") },
    { 75, QT_TRANSLATE_NOOP("Sync::Display", "Keypad 4") },
    { 76, QT_TRANSLATE_NOOP("Sync::Display", "Keypad 5") },
    { 77, QT_TRANSLATE_NOOP("Sync::Display", "Keypad 6") },
    { 78, QT_TRANSLATE_NOOP("Sync::Display", "Keypad +") },
    { 79, QT_TRANSLATE_NOOP("Sync::Display", "Keypad 1") },
    { 80, QT_TRANSLATE_NOOP("Sync::Display", "Keypad 2") },
    { 81, QT_TRANSLATE_NOOP("Sync::Display", "Keypad 3") },
    { 82, QT_TRANSLATE_NOOP("Sync::Display", "Keypad 0") },
    { 83, QT_TRANSLATE_NOOP("Sync::Display", "Keypad .") },
    { 87, "F11" },
    { 88, "F12" },
    { 100, "F13" },
    { 101, "F14" },
    { 102, "F15" },
    { 141, QT_TRANSLATE_NOOP("Sync::Display", "Keypad =") },
    { 156, QT_TRANSLATE_NOOP("Sync::Display", "Keypad Enter") },
    { 157, QT_TRANSLATE_NOOP("Sync::Display", "Right Ctrl") },
    { 181, QT_TRANSLATE_NOOP("Sync::Display", "Keypad /") },
    { 183, QT_TRANSLATE_NOOP("Sync::Display", "Print Screen") },
    { 184, QT_TRANSLATE_NOOP("Sync::Display", "Right Alt") },
    { 197, QT_TRANSLATE_NOOP("Sync::Display", "Pause") },
    { 199, QT_TRANSLATE_NOOP("Sync::Display", "Home") },
    { 200, QT_TRANSLATE_NOOP("Sync::Display", "Up") },
    { 201, QT_TRANSLATE_NOOP("Sync::Display", "Page Up") },
    { 203, QT_TRANSLATE_NOOP("Sync::Display", "Left") },
    { 205, QT_TRANSLATE_NOOP("Sync::Display", "Right") },
    { 207, QT_TRANSLATE_NOOP("Sync::Display", "End") },
    { 208, QT_TRANSLATE_NOOP("Sync::Display", "Down") },
    { 209, QT_TRANSLATE_NOOP("Sync::Display", "Page Down") },
    { 210, QT_TRANSLATE_NOOP("Sync::Display", "Insert") },
    { 211, QT_TRANSLATE_NOOP("Sync::Display", "Delete") },
    { 219, QT_TRANSLATE_NOOP("Sync::Display", "Left Windows") },
    { 220, QT_TRANSLATE_NOOP("Sync::Display", "Right Windows") },
};

QString mouseButton(int number)
{
    switch (number) {
        case 1:
            return translated(QT_TRANSLATE_NOOP("Sync::Display", "Left Mouse Button"));
        case 2:
            return translated(QT_TRANSLATE_NOOP("Sync::Display", "Right Mouse Button"));
        case 3:
            return translated(QT_TRANSLATE_NOOP("Sync::Display", "Middle Mouse Button"));
        default:
            return translated(QT_TRANSLATE_NOOP("Sync::Display", "Mouse %1")).arg(number);
    }
}

QString baseKeyName(const QString& base)
{
    bool numeric = false;
    const int code = base.toInt(&numeric);
    if (numeric) {
        if (code == 0)
            return QObject::tr("Not bound");
        // LWJGL 2 numbers the mouse buttons from -100 up: -100 is the left button, -97 the fourth
        if (code < 0 && code >= -140)
            return mouseButton(code + 101);
        for (const LegacyKey& key : kLegacyKeys) {
            if (key.code == code)
                return translated(key.name);
        }
        return base;
    }

    const QLatin1String keyboard("key.keyboard.");
    const QLatin1String mouse("key.mouse.");
    const QLatin1String scancode("scancode.");
    if (base.startsWith(keyboard)) {
        const QString id = base.mid(keyboard.size());
        if (id == QLatin1String("unknown"))
            return QObject::tr("Not bound");
        for (const NamedKey& key : kNamedKeys) {
            if (id == QLatin1String(key.id))
                return translated(key.name);
        }
        return id.isEmpty() ? base : titleCase(id);
    }
    if (base.startsWith(mouse)) {
        const QString id = base.mid(mouse.size());
        if (id == QLatin1String("left"))
            return mouseButton(1);
        if (id == QLatin1String("right"))
            return mouseButton(2);
        if (id == QLatin1String("middle"))
            return mouseButton(3);
        bool ok = false;
        const int number = id.toInt(&ok);
        return ok ? mouseButton(number) : base;
    }
    if (base.startsWith(scancode))
        return QObject::tr("Scan code %1").arg(base.mid(scancode.size()));
    return base;
}

QString modifierName(const QString& modifier)
{
    const QString upper = modifier.trimmed().toUpper();
    if (upper == QLatin1String("CONTROL"))
        return translated(QT_TRANSLATE_NOOP("Sync::Display", "Ctrl"));
    if (upper == QLatin1String("SHIFT"))
        return translated(QT_TRANSLATE_NOOP("Sync::Display", "Shift"));
    if (upper == QLatin1String("ALT"))
        return translated(QT_TRANSLATE_NOOP("Sync::Display", "Alt"));
    return QString();  // NONE, and anything we have not heard of, adds nothing
}

QString percent(double fraction)
{
    return QString::number(qRound(fraction * 100.0)) + QLatin1Char('%');
}

QString onOff(bool on)
{
    return on ? QObject::tr("On") : QObject::tr("Off");
}

QString unquoted(const QString& text)
{
    if (text.size() >= 2 && text.startsWith(QLatin1Char('"')) && text.endsWith(QLatin1Char('"')))
        return text.mid(1, text.size() - 2);
    return text;
}

QString capitalised(QString text)
{
    if (!text.isEmpty())
        text[0] = text.at(0).toUpper();
    return text;
}

// "ONE_FRAME" is how Sodium stores a choice; "One frame" is how a person says it
QString asWords(const QString& text)
{
    bool hasLetter = false;
    for (const QChar c : text) {
        if (c.isLower())
            return text;
        hasLetter = hasLetter || c.isLetter();
    }
    if (!hasLetter)
        return text;
    QString words = text.toLower();
    words.replace(QLatin1Char('_'), QLatin1Char(' '));
    return capitalised(words);
}

struct EnumLabel {
    const char* key;
    const char* value;
    const char* text;
};

const EnumLabel kEnumLabels[] = {
    { "graphicsMode", "0", QT_TRANSLATE_NOOP("Sync::Display", "Fast") },
    { "graphicsMode", "1", QT_TRANSLATE_NOOP("Sync::Display", "Fancy") },
    { "graphicsMode", "2", QT_TRANSLATE_NOOP("Sync::Display", "Fabulous") },
    { "particles", "0", QT_TRANSLATE_NOOP("Sync::Display", "All") },
    { "particles", "1", QT_TRANSLATE_NOOP("Sync::Display", "Decreased") },
    { "particles", "2", QT_TRANSLATE_NOOP("Sync::Display", "Minimal") },
    { "attackIndicator", "0", QT_TRANSLATE_NOOP("Sync::Display", "Off") },
    { "attackIndicator", "1", QT_TRANSLATE_NOOP("Sync::Display", "Crosshair") },
    { "attackIndicator", "2", QT_TRANSLATE_NOOP("Sync::Display", "Hotbar") },
    { "narrator", "0", QT_TRANSLATE_NOOP("Sync::Display", "Off") },
    { "narrator", "1", QT_TRANSLATE_NOOP("Sync::Display", "All") },
    { "narrator", "2", QT_TRANSLATE_NOOP("Sync::Display", "Chat") },
    { "narrator", "3", QT_TRANSLATE_NOOP("Sync::Display", "System") },
    { "chatVisibility", "0", QT_TRANSLATE_NOOP("Sync::Display", "Shown") },
    { "chatVisibility", "1", QT_TRANSLATE_NOOP("Sync::Display", "Commands only") },
    { "chatVisibility", "2", QT_TRANSLATE_NOOP("Sync::Display", "Hidden") },
    { "ao", "0", QT_TRANSLATE_NOOP("Sync::Display", "Off") },
    { "ao", "1", QT_TRANSLATE_NOOP("Sync::Display", "Minimum") },
    { "ao", "2", QT_TRANSLATE_NOOP("Sync::Display", "Maximum") },
};

struct LanguageName {
    const char* code;
    const char* name;
};

const LanguageName kLanguages[] = {
    { "en_us", QT_TRANSLATE_NOOP("Sync::Display", "English (US)") },
    { "en_gb", QT_TRANSLATE_NOOP("Sync::Display", "English (UK)") },
    { "de_de", QT_TRANSLATE_NOOP("Sync::Display", "German") },
    { "fr_fr", QT_TRANSLATE_NOOP("Sync::Display", "French") },
    { "es_es", QT_TRANSLATE_NOOP("Sync::Display", "Spanish (Spain)") },
    { "es_mx", QT_TRANSLATE_NOOP("Sync::Display", "Spanish (Mexico)") },
    { "it_it", QT_TRANSLATE_NOOP("Sync::Display", "Italian") },
    { "pt_br", QT_TRANSLATE_NOOP("Sync::Display", "Portuguese (Brazil)") },
    { "pt_pt", QT_TRANSLATE_NOOP("Sync::Display", "Portuguese (Portugal)") },
    { "ru_ru", QT_TRANSLATE_NOOP("Sync::Display", "Russian") },
    { "ja_jp", QT_TRANSLATE_NOOP("Sync::Display", "Japanese") },
    { "ko_kr", QT_TRANSLATE_NOOP("Sync::Display", "Korean") },
    { "zh_cn", QT_TRANSLATE_NOOP("Sync::Display", "Chinese (Simplified)") },
    { "zh_tw", QT_TRANSLATE_NOOP("Sync::Display", "Chinese (Traditional)") },
    { "nl_nl", QT_TRANSLATE_NOOP("Sync::Display", "Dutch") },
    { "pl_pl", QT_TRANSLATE_NOOP("Sync::Display", "Polish") },
    { "sv_se", QT_TRANSLATE_NOOP("Sync::Display", "Swedish") },
    { "tr_tr", QT_TRANSLATE_NOOP("Sync::Display", "Turkish") },
    { "uk_ua", QT_TRANSLATE_NOOP("Sync::Display", "Ukrainian") },
    { "cs_cz", QT_TRANSLATE_NOOP("Sync::Display", "Czech") },
    { "fi_fi", QT_TRANSLATE_NOOP("Sync::Display", "Finnish") },
    { "da_dk", QT_TRANSLATE_NOOP("Sync::Display", "Danish") },
    { "nb_no", QT_TRANSLATE_NOOP("Sync::Display", "Norwegian") },
    { "hu_hu", QT_TRANSLATE_NOOP("Sync::Display", "Hungarian") },
};

QString packList(const QString& value)
{
    QList<PackList::Entry> entries;
    if (!PackList::parse(value, entries))
        return value;
    if (entries.isEmpty())
        return QObject::tr("(none)");

    constexpr qsizetype Shown = 4;
    QStringList names;
    for (qsizetype i = 0; i < entries.size() && i < Shown; ++i) {
        QString name = entries.at(i).id;
        if (name == QLatin1String("vanilla"))
            name = QObject::tr("Default");
        else if (name.startsWith(QLatin1String("file/")))
            name = name.mid(5);
        names.append(name);
    }
    QString text = names.join(QStringLiteral(", "));
    if (entries.size() > Shown)
        text += QObject::tr(" and %1 more").arg(entries.size() - Shown);
    return text;
}

}  // namespace

QString skipReasonCode(SkipReason reason)
{
    switch (reason) {
        case SkipReason::KeyNotInTarget:
            return QStringLiteral("key-not-in-target");
        case SkipReason::FileNotInTarget:
            return QStringLiteral("file-not-in-target");
        case SkipReason::ShapeMismatch:
            return QStringLiteral("shape-mismatch");
        case SkipReason::PackNotInstalled:
            return QStringLiteral("pack-not-installed");
        case SkipReason::ShaderPackNotInstalled:
            return QStringLiteral("shader-pack-not-installed");
        case SkipReason::FileUnparseable:
            return QStringLiteral("file-unparseable");
        case SkipReason::OutOfRange:
            return QStringLiteral("out-of-range");
        case SkipReason::NoMergeHook:
            return QStringLiteral("no-merge-hook");
        case SkipReason::StoreNewer:
            return QStringLiteral("store-newer");
        case SkipReason::NoBaseline:
            return QStringLiteral("no-baseline");
    }
    return QStringLiteral("unknown");
}

QString skipReasonText(SkipReason reason)
{
    switch (reason) {
        case SkipReason::KeyNotInTarget:
            return QObject::tr("The instance does not have this setting.");
        case SkipReason::FileNotInTarget:
            return QObject::tr("The instance does not have this file.");
        case SkipReason::ShapeMismatch:
            return QObject::tr("The instance writes this setting in a different way.");
        case SkipReason::PackNotInstalled:
            return QObject::tr("The resource pack is not installed in the instance.");
        case SkipReason::ShaderPackNotInstalled:
            return QObject::tr("The shader pack is not installed in the instance.");
        case SkipReason::FileUnparseable:
            return QObject::tr("The file could not be read.");
        case SkipReason::OutOfRange:
            return QObject::tr("This version of Minecraft does not take the shared value, so the instance keeps its own.");
        case SkipReason::NoMergeHook:
            return QObject::tr("The launcher cannot merge server lists.");
        case SkipReason::StoreNewer:
            return QObject::tr("The shared value is newer than this instance.");
        case SkipReason::NoBaseline:
            return QObject::tr("This is the first time the instance is seen.");
    }
    return QString();
}

QString friendlyKeyName(const QString& key)
{
    const QLatin1String bindPrefix("key_key.");
    if (key.startsWith(bindPrefix)) {
        const QString name = key.mid(bindPrefix.size());
        if (const char* title = find(kBindTitles, name))
            return translated(title);
        // key_key.hotbar.3
        if (name.startsWith(QLatin1String("hotbar."))) {
            bool ok = false;
            const int slot = name.mid(7).toInt(&ok);
            if (ok)
                return QObject::tr("Hotbar Slot %1").arg(slot);
        }
        return key;
    }
    const QLatin1String soundPrefix("soundCategory_");
    if (key.startsWith(soundPrefix)) {
        if (const char* title = find(kSoundTitles, key.mid(soundPrefix.size())))
            return translated(title);
        return key;
    }
    const QLatin1String skinPrefix("modelPart_");
    if (key.startsWith(skinPrefix)) {
        if (const char* title = find(kSkinTitles, key.mid(skinPrefix.size())))
            return translated(title);
        return key;
    }
    if (const char* title = find(kOptionTitles, key))
        return translated(title);
    return key;
}

QString friendlyKeyCode(const QString& value)
{
    const QString text = value.trimmed();
    if (text.isEmpty())
        return QObject::tr("Not bound");

    // Forge and NeoForge write "key.keyboard.k:CONTROL,SHIFT"
    const qsizetype colon = text.indexOf(QLatin1Char(':'));
    const QString name = baseKeyName(colon < 0 ? text : text.left(colon));
    if (colon < 0)
        return name;

    QStringList parts;
    for (const QString& modifier : text.mid(colon + 1).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QString shown = modifierName(modifier);
        if (!shown.isEmpty())
            parts.append(shown);
    }
    parts.append(name);
    return parts.join(QStringLiteral(" + "));
}

double fovDegrees(const QString& value)
{
    bool ok = false;
    const double number = value.trimmed().toDouble(&ok);
    if (!ok || !std::isfinite(number))
        return -1;
    // (degrees - 70) / 40 is at most 1.0 and at least -1.0 in any file the game writes
    if (number >= -2.0 && number <= 2.0)
        return 70.0 + 40.0 * number;
    if (number >= 30.0 && number <= 110.0)
        return number;
    return -1;
}

QString friendlyValue(const QString& key, const QString& value)
{
    if (isKeyBind(key))
        return friendlyKeyCode(value);

    const QString text = value.trimmed();
    if (text.isEmpty())
        return QObject::tr("(none)");

    bool isNumber = false;
    const double number = text.toDouble(&isNumber);
    isNumber = isNumber && std::isfinite(number);

    if (key == QLatin1String("fov")) {
        const double degrees = fovDegrees(text);
        if (degrees >= 0)
            return QString::number(qRound(degrees));
    } else if (key.startsWith(QLatin1String("soundCategory_")) && isNumber) {
        return percent(number);
    } else if (key == QLatin1String("mouseSensitivity") && isNumber) {
        // the slider runs to 200 percent, and the file's 0.5 is the middle of it
        return percent(number * 2.0);
    } else if (key == QLatin1String("gamma") && isNumber) {
        if (number <= 0.0)
            return QObject::tr("Moody");
        if (number >= 1.0)
            return QObject::tr("Bright");
        return percent(number);
    } else if (key == QLatin1String("guiScale") && text == QLatin1String("0")) {
        return QObject::tr("Auto");
    } else if (key == QLatin1String("maxFps") && isNumber && number >= 260) {
        return QObject::tr("Unlimited");
    } else if (key == QLatin1String("lang")) {
        const QString code = text.toLower();
        for (const LanguageName& language : kLanguages) {
            if (code == QLatin1String(language.code))
                return translated(language.name);
        }
        return text;
    } else if (key == QLatin1String("resourcePacks")) {
        return packList(text);
    } else if (key == QLatin1String("renderClouds") && text.startsWith(QLatin1Char('"'))) {
        const QString mode = unquoted(text);
        if (mode == QLatin1String("true"))
            return QObject::tr("Fancy");
        if (mode == QLatin1String("false"))
            return QObject::tr("Off");
        return capitalised(mode);
    }

    for (const EnumLabel& label : kEnumLabels) {
        if (key == QLatin1String(label.key) && text == QLatin1String(label.value))
            return translated(label.text);
    }

    switch (shapeOf(key, text)) {
        case ValueShape::Boolean:
            return onOff(text == QLatin1String("true"));
        case ValueShape::QuotedString: {
            const QString words = capitalised(asWords(unquoted(text)));
            return words.isEmpty() ? QObject::tr("(none)") : words;
        }
        default:
            return text;
    }
}

QString describe(const Change& change)
{
    if (change.key.isEmpty()) {
        const QString name = categoryInfo(change.category).name;
        if (change.additions > 0)
            return QObject::tr("%1: %2 added").arg(name, QObject::tr("%Ln servers", "", change.additions));
        return QObject::tr("%1: updated").arg(name);
    }
    return QObject::tr("%1: %2 to %3")
        .arg(friendlyKeyName(change.key), friendlyValue(change.key, change.from), friendlyValue(change.key, change.to));
}

QString describe(const Skip& skip)
{
    const QString name = skip.key.isEmpty() ? skip.file : friendlyKeyName(skip.key);
    return QStringLiteral("%1: %2").arg(name, skip.detail.isEmpty() ? skipReasonText(skip.reason) : skip.detail);
}

PlanSummary summarize(const Plan& plan)
{
    PlanSummary summary;
    summary.instance = plan.instance;
    summary.outcome = plan.outcome;

    QHash<Category, CategoryCount> counts;
    for (const Change& change : plan.changes) {
        counts[change.category].changes += 1;
        summary.changeLines.append(describe(change));
    }
    for (const Skip& skip : plan.skipped) {
        counts[skip.category].skipped += 1;
        summary.skipLines.append(describe(skip));
    }
    summary.totalChanges = int(plan.changes.size());
    summary.totalSkipped = int(plan.skipped.size());

    for (const Category category : categoryOrder()) {
        const auto hit = counts.constFind(category);
        if (hit == counts.constEnd())
            continue;
        CategoryCount count = *hit;
        count.category = category;
        summary.counts.append(count);
    }
    return summary;
}

}  // namespace Sync
