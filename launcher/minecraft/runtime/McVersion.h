// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Portal Launcher - runtime
 *
 *  Minecraft version numbers: "1.21.1", "1.16", "26.1.2", "1.21.4-pre1".
 *  Weekly snapshots ("24w14a") do not say where they sit in the order, so
 *  they parse as invalid and callers fall back to their cautious defaults.
 */
#pragma once

#include <QString>

namespace Runtime {

class McVersion {
   public:
    McVersion() = default;
    static McVersion parse(const QString& text);

    bool isValid() const { return m_valid; }
    bool isPreRelease() const { return m_preRelease; }

    int major() const { return m_parts[0]; }
    int minor() const { return m_parts[1]; }
    int patch() const { return m_parts[2]; }

    /** 26.1 and later count years and drops instead of "1.x", and ship without obfuscation. */
    bool isYearly() const { return m_valid && major() >= 26; }

    bool atLeast(int major, int minor, int patch = 0) const;
    /** Pre-releases sort just below the release they lead up to. Invalid versions sort below everything. */
    int compare(const McVersion& other) const;

    /** "1.21" and "1.21.0" come back as given in `parse`, never rewritten. */
    QString toString() const { return m_text; }

    friend bool operator==(const McVersion& a, const McVersion& b) { return a.compare(b) == 0; }
    friend bool operator<(const McVersion& a, const McVersion& b) { return a.compare(b) < 0; }

   private:
    QString m_text;
    int m_parts[3] = { 0, 0, 0 };
    bool m_valid = false;
    bool m_preRelease = false;
};

/** The Java a version of the game needs at least: 8, 16, 17, 21 or 25. 0 when the version is unknown. */
int requiredJavaMajor(const McVersion& version);

/** True for "24w14a" style names. */
bool looksLikeWeeklySnapshot(const QString& text);

}  // namespace Runtime
