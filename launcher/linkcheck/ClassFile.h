// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArrayView>

#include <functional>
#include <vector>

// What one Java class has, and what it takes from others. Java looks each of those up by name when the line that
// needs it runs, and not before: a mod that asks for something another mod no longer has starts fine and breaks an hour later.
// Here it is read from the file, without running anything.
namespace LinkCheck {

// A name as a number. Two that are not the same get the same one about never.
using Mark = quint64;
Mark markOf(QByteArrayView text);
// A field or method: its name and what it takes and gives.
Mark markOf(bool field, QByteArrayView name, QByteArrayView type);

struct Shape {
    Mark above = 0;  // the class it is made from, 0 for none
    std::vector<Mark> faces;
    std::vector<Mark> members;  // in order, for looking up
    bool has(Mark member) const;
};

struct Asked {
    QByteArrayView owner;
    QByteArrayView name;
    QByteArrayView type;
    bool field = false;
};

// Views are into `bytes`. False when it is no class, or one of a kind not known here.
bool readClass(QByteArrayView bytes, QByteArrayView* name, Shape* shape, const std::function<void(const Asked&)>& asks);

}  // namespace LinkCheck
