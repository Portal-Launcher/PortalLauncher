// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include "minecraft/sync/OptionsDocument.h"

// Minecraft's own settings file (options.txt) as something a person can edit: what each line is
// called, what kind of value it takes, and how to write a new one the way the game wrote the old.
// Only the bytes of a changed value are ever touched, so lines nobody here knows, their order and
// the line ends stay exactly as the game left them.
namespace GameOptions {

enum class Kind {
    Toggle,
    Slider,  // a number with two known ends
    Number,
    Choice,
    Key,  // a key or a mouse button
    List,
    Text,
};

struct Choice {
    QString value;  // as the file has it
    QString label;
};

struct Option {
    QString key;
    QString title;
    // video, audio, controls, keys, accessibility, chat, skin, resource-packs or other
    QString group;
    Kind kind = Kind::Text;
    // As the file has it, and in words.
    QString value;
    QString shown;
    // For Text: without the quotes the newer versions put around it.
    QString text;
    // For Slider, in the unit the game's own settings screen uses.
    double number = 0;
    double from = 0;
    double to = 0;
    double step = 1;
    QList<Choice> choices;
    // Other keys bound to the same button, by name.
    QStringList clashes;
};

// Every setting in the file that is the person's to change, in the order of the groups.
QList<Option> options(const Sync::OptionsDocument& file);
QString groupTitle(const QString& group);

// Whether the game's own slider reaches this value of the file. True for a setting without one, and for the size of
// the interface, whose end depends on the screen.
bool withinReach(const QString& key, const QString& value);

// What a new value looks like in the file, or what is wrong with it. `input` is a file value for
// toggles, choices and keys, a plain number for sliders, and what was typed for the rest.
struct Value {
    QString text;
    QString problem;
    bool ok() const { return problem.isEmpty(); }
};
Value valueFor(const Option& option, const QString& input);
// The words for a slider that stands at `number`, before anything is saved.
QString sliderWords(const Option& option, double number);

// The name the game has for a key that was just pressed, or nothing when it has none. `scanCode` is
// what the system reports; it tells the left Shift from the right one, and keys stay where they are
// on a keyboard with another layout, as they do in the game. `legacy`: the numbers used up to 1.12.
enum class ScanCodes { None, Windows, Evdev };
QString keyFor(int key, bool keypad, quint32 scanCode, ScanCodes codes, bool legacy);
// The same for a Qt::MouseButton.
QString mouseFor(int button, bool legacy);
QString unbound(bool legacy);
bool isLegacyKey(const QString& value);

// Minecraft 26.2 and newer can draw with OpenGL or Vulkan and keeps the choice in options.txt.
extern const QString GraphicsKey;
bool offersGraphicsChoice(const QString& minecraftVersion);

// Reading and writing the file itself. Both belong on a worker thread.
struct Contents {
    enum class State { Ready, Missing, Unreadable };
    State state = State::Missing;
    QByteArray bytes;
};
Contents read(const QString& path);

struct Saved {
    bool ok = false;
    QString problem;
    // The whole file before and after, for taking it back.
    QByteArray before;
    QByteArray after;
};
// Sets these values in the file as it is now. The file as it was goes to `backups` first when that is
// named; without that copy nothing is written.
Saved write(const QString& path, const QMap<QString, QString>& values, const QString& backups);
// Puts `before` back, unless the file is no longer what the save left.
Saved takeBack(const QString& path, const Saved& saved);

}  // namespace GameOptions
