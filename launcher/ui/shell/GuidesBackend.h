// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QVariantList>

#include "portalsettings/HelpIndex.h"

namespace Portal {

// The guides on portallauncher.com, found from inside Portal: by the command palette, by a settings search that found
// nothing, and by the windows that say something went wrong. The list comes with Portal. Once a week at most, when somebody
// looks for one, the site is asked for a newer list in Portal's language: a plain file, with nothing about the player.
class Guides : public QObject {
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)

   public:
    explicit Guides(QObject* parent = nullptr);
    static Guides* of(QObject* window);

    int revision() const { return m_revision; }

    // [{slug, title, answer, part, at, score}], best first.
    Q_INVOKABLE QVariantList find(const QString& typed, int most);
    // In the browser, at the part with this id when there is one.
    Q_INVOKABLE void open(const QString& slug, const QString& at = QString());

   signals:
    void changed();

   private:
    void ready();
    void refresh();
    void take(const PortalSettings::HelpIndex& index);
    QString file() const;

    PortalSettings::HelpIndex m_index;
    // The language the list is in, as the site writes it in an address. Empty: English.
    QString m_path;
    bool m_ready = false;
    bool m_asking = false;
    int m_revision = 0;
};

}  // namespace Portal
