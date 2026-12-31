// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDialog>
#include <QVariantMap>

class QCheckBox;
class QDialogButtonBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QTreeWidget;

namespace Portal {
class JoinMods;
class Together;
}

/** Which instance goes into a friend's world, when Portal cannot tell. */
class ChooseInstanceDialog : public QDialog {
    Q_OBJECT

   public:
    ChooseInstanceDialog(Portal::Together* together, const QString& friendName, const QVariantMap& game, QWidget* parent = nullptr);

    // Empty when none was chosen.
    QString instanceId() const;
    bool packWanted() const { return m_pack; }

   private:
    QListWidget* m_list;
    bool m_pack = false;
};

/** The mods a friend's world runs and this PC does not have yet: what they are, and getting them.
 *  It is on the screen while JoinMods has something to say, and says what the new window says about it.
 */
class JoinModsDialog : public QDialog {
    Q_OBJECT

   public:
    explicit JoinModsDialog(Portal::JoinMods* join, QWidget* parent = nullptr);

    void reject() override;

   private:
    void fill();

    Portal::JoinMods* m_join;
    QLabel* m_title;
    QLabel* m_detail;
    QTreeWidget* m_mods;
    QCheckBox* m_looks;
    QProgressBar* m_bar;
    QLabel* m_warning;
    QPushButton* m_get;
    QPushButton* m_asIs;
    QPushButton* m_again;
    QPushButton* m_page;
    QPushButton* m_back;
};

/** What a start of a game or a pack asks: the question comes with its words and its answers. Returns the key of the answer. */
QVariantMap askLaunchQuestion(const QVariantMap& question, QWidget* parent);
