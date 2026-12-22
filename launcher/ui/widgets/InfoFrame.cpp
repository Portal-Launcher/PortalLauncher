// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2022 flowln <flowlnlnln@gmail.com>
 *  Copyright (c) 2023 Trial97 <alexandru.tripon97@gmail.com>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include <QLabel>
#include <QMessageBox>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextCursor>
#include <QTextDocument>
#include <QToolTip>

#include "InfoFrame.h"
#include "ui_InfoFrame.h"

#include "DesktopServices.h"
#include "WebAddress.h"
#include "ui/dialogs/CustomMessageBox.h"

void setupLinkToolTip(QLabel* label)
{
    QObject::connect(label, &QLabel::linkHovered, label, [label](const QString& link) {
        if (auto url = QUrl(link); !url.isValid() || (url.scheme() != "http" && url.scheme() != "https"))
            return;
        label->setToolTip(link);
    });
}

InfoFrame::InfoFrame(QWidget* parent) : QFrame(parent), ui(new Ui::InfoFrame)
{
    ui->setupUi(this);
    ui->descriptionLabel->setHidden(true);
    ui->nameLabel->setHidden(true);
    ui->licenseLabel->setHidden(true);
    ui->issueTrackerLabel->setHidden(true);

    setupLinkToolTip(ui->iconLabel);
    setupLinkToolTip(ui->descriptionLabel);
    setupLinkToolTip(ui->nameLabel);
    setupLinkToolTip(ui->licenseLabel);
    setupLinkToolTip(ui->issueTrackerLabel);
    updateHiddenState();

    connect(ui->nameLabel, &QLabel::linkActivated, this, [](const QString& link) { DesktopServices::openWeb(QUrl(link)); });
    connect(ui->issueTrackerLabel, &QLabel::linkActivated, this, [](const QString& link) { DesktopServices::openWeb(QUrl(link)); });
    connect(ui->descriptionLabel, &QLabel::linkActivated, this, &InfoFrame::descriptionEllipsisHandler);
    connect(ui->licenseLabel, &QLabel::linkActivated, this, &InfoFrame::licenseEllipsisHandler);
    for (QLabel* label : { ui->nameLabel, ui->descriptionLabel, ui->licenseLabel, ui->issueTrackerLabel }) {
        label->setTextFormat(Qt::RichText);
        label->setOpenExternalLinks(false);
    }
}

InfoFrame::~InfoFrame()
{
    delete ui;
}

void InfoFrame::updateWithMod(Mod& m)
{
    QString text = linkTo(m.homepage(), renderColorCodes(m.name().isEmpty() ? m.internalId() : m.name()));
    if (!m.authors().isEmpty())
        text += " by " + m.authors().join(", ").toHtmlEscaped();

    setName(text);

    if (m.description().isEmpty()) {
        setDescription(QString());
    } else {
        setDescription(renderColorCodes(m.description()));
    }

    const auto pixmap = m.icon({ 64, 64 });
    if (pixmap.isNull()) {
        m.loadIcon();
        setImage(m.fallbackIcon().pixmap({ 64, 64 }));
    } else {
        setImage(pixmap);
    }

    auto licenses = m.licenses();
    QString licenseText = "";
    if (!licenses.empty()) {
        for (auto l : licenses) {
            if (!licenseText.isEmpty()) {
                licenseText += "<br>";  // a line for each
            }
            licenseText += linkTo(l.url, (l.name.isEmpty() ? l.url : l.name).toHtmlEscaped());
            if (!l.description.isEmpty() && l.description != l.name) {
                licenseText += " " + l.description.toHtmlEscaped();
            }
        }
    }
    if (!licenseText.isEmpty()) {
        setLicense(tr("License: %1").arg(licenseText));
    } else {
        setLicense();
    }

    QString issueTracker = "";
    if (!m.issueTracker().isEmpty()) {
        issueTracker += tr("Report issues to: ");
        issueTracker += linkTo(m.issueTracker(), m.issueTracker().toHtmlEscaped());
    }
    setIssueTracker(issueTracker);
}

void InfoFrame::updateWithResource(const Resource& resource)
{
    setName(linkTo(resource.homepage(), renderColorCodes(resource.name())));

    setImage();
}

QString InfoFrame::linkTo(const QString& address, const QString& html)
{
    const QUrl url(address.trimmed());
    if (!isWebAddress(url))
        return html;
    return "<a href=\"" + QString::fromUtf8(url.toEncoded()).toHtmlEscaped() + "\">" + html + "</a>";
}

QString InfoFrame::renderColorCodes(QString input)
{
    // We have to manually set the colors for use.
    //
    // A color is set using §x, with x = a hex number from 0 to f.
    //
    // We traverse the description and, when one of those is found, we create
    // a span element with that color set.
    //
    // TODO: Wrap links inside <a> tags

    // https://minecraft.wiki/w/Formatting_codes#Color_codes
    const QMap<QChar, QString> color_codes_map = { { '0', "#000000" }, { '1', "#0000AA" }, { '2', "#00AA00" }, { '3', "#00AAAA" },
                                                   { '4', "#AA0000" }, { '5', "#AA00AA" }, { '6', "#FFAA00" }, { '7', "#AAAAAA" },
                                                   { '8', "#555555" }, { '9', "#5555FF" }, { 'a', "#55FF55" }, { 'b', "#55FFFF" },
                                                   { 'c', "#FF5555" }, { 'd', "#FF55FF" }, { 'e', "#FFFF55" }, { 'f', "#FFFFFF" } };
    // https://minecraft.wiki/w/Formatting_codes#Formatting_codes
    const QMap<QChar, QString> formatting_codes_map = { { 'l', "b" }, { 'm', "s" }, { 'n', "u" }, { 'o', "i" } };

    QString html("<html>");
    QList<QString> tags{};

    auto it = input.constBegin();
    while (it != input.constEnd()) {
        // is current char § and is there a following char
        if (*it == u'§' && (it + 1) != input.constEnd()) {
            const auto& code = *(++it);  // incrementing here!

            const auto color_entry = color_codes_map.constFind(code);
            const auto tag_entry = formatting_codes_map.constFind(code);

            if (color_entry != color_codes_map.constEnd()) {  // color code
                html += QString("<span style=\"color: %1;\">").arg(color_entry.value());
                tags << "span";
            } else if (tag_entry != formatting_codes_map.constEnd()) {  // formatting code
                html += QString("<%1>").arg(tag_entry.value());
                tags << tag_entry.value();
            } else if (code == 'r') {  // reset all formatting
                while (!tags.isEmpty()) {
                    html += QString("</%1>").arg(tags.takeLast());
                }
            } else {  // pass unknown codes through
                html += QString("§%1").arg(QString(code).toHtmlEscaped());
            }
        } else {
            html += QString(*it).toHtmlEscaped();
        }
        it++;
    }
    while (!tags.isEmpty()) {
        html += QString("</%1>").arg(tags.takeLast());
    }
    html += "</html>";

    html.replace("\n", "<br>");
    return html;
}

void InfoFrame::updateWithDataPack(DataPack& data_pack)
{
    setName(linkTo(data_pack.homepage(), renderColorCodes(data_pack.name())));
    setDescription(renderColorCodes(data_pack.description()));

    const auto pixmap = data_pack.icon({ 64, 64 });
    if (pixmap.isNull()) {
        data_pack.loadIcon();
        setImage(data_pack.fallbackIcon().pixmap({ 64, 64 }));
    } else {
        setImage(pixmap);
    }
}

void InfoFrame::updateWithTexturePack(TexturePack& texture_pack)
{
    setName(linkTo(texture_pack.homepage(), renderColorCodes(texture_pack.name())));
    setDescription(renderColorCodes(texture_pack.description()));

    const auto pixmap = texture_pack.icon({ 64, 64 });
    if (pixmap.isNull()) {
        texture_pack.loadIcon();
        setImage(texture_pack.fallbackIcon().pixmap({ 64, 64 }));
    } else {
        setImage(pixmap);
    }
}

void InfoFrame::setWords(const QString& name, const QString& description)
{
    setName(renderColorCodes(name));
    setDescription(renderColorCodes(description.trimmed()));
}

void InfoFrame::clear()
{
    setName();
    setDescription();
    setImage();
    setLicense();
    setIssueTracker();
}

void InfoFrame::updateHiddenState()
{
    if (ui->descriptionLabel->isHidden() && ui->nameLabel->isHidden() && ui->licenseLabel->isHidden() &&
        ui->issueTrackerLabel->isHidden()) {
        setHidden(true);
    } else {
        setHidden(false);
    }
}

void InfoFrame::setName(QString text)
{
    resetScroll();
    if (text.isEmpty()) {
        ui->nameLabel->setHidden(true);
    } else {
        ui->nameLabel->setText(text);
        ui->nameLabel->setHidden(false);
    }
    updateHiddenState();
}

QString InfoFrame::shortened(const QString& html, QString& whole)
{
    // Counted and cut as text, so no tag is ever cut in two.
    constexpr int most = 290;
    QTextDocument doc;
    doc.setHtml(html.trimmed());
    if (doc.characterCount() <= most)
        return html.trimmed();
    whole = html;
    QTextCursor cursor(&doc);
    cursor.movePosition(QTextCursor::End);
    cursor.setPosition(most, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    cursor.insertHtml("<a href=\"#mod_desc\">...</a>");
    return doc.toHtml();
}

void InfoFrame::setDescription(QString text)
{
    ui->descriptionLabel->setHidden(text.isEmpty());
    updateHiddenState();
    if (text.isEmpty())
        return;
    ui->descriptionLabel->setToolTip("");
    // more than one empty line says no more than one does
    static const QRegularExpression emptyLines("(?:<br>\\s*){3,}");
    ui->descriptionLabel->setText(shortened(text.replace(emptyLines, "<br><br>"), m_description));
}

void InfoFrame::setLicense(QString text)
{
    ui->licenseLabel->setHidden(text.isEmpty());
    updateHiddenState();
    if (text.isEmpty())
        return;
    ui->licenseLabel->setToolTip("");
    ui->licenseLabel->setText(shortened(text, m_license));
}

void InfoFrame::setIssueTracker(QString text)
{
    if (text.isEmpty()) {
        ui->issueTrackerLabel->setHidden(true);
    } else {
        ui->issueTrackerLabel->setText(text);
        ui->issueTrackerLabel->setHidden(false);
    }
    updateHiddenState();
}

void InfoFrame::setImage(QPixmap img)
{
    if (img.isNull()) {
        ui->iconLabel->setHidden(true);
    } else {
        ui->iconLabel->setHidden(false);
        ui->iconLabel->setPixmap(img);
    }
}

void InfoFrame::descriptionEllipsisHandler(QString link)
{
    if (link != "#mod_desc") {
        DesktopServices::openWeb(QUrl(link));
        return;
    }
    if (!m_current_box) {
        m_current_box = CustomMessageBox::selectable(this, "", m_description);
        m_current_box->setTextFormat(Qt::RichText);
        connect(m_current_box, &QMessageBox::finished, this, &InfoFrame::boxClosed);
        m_current_box->show();
    } else {
        m_current_box->setText(m_description);
    }
}

void InfoFrame::licenseEllipsisHandler(QString link)
{
    if (link != "#mod_desc") {
        DesktopServices::openWeb(QUrl(link));
        return;
    }
    if (!m_current_box) {
        m_current_box = CustomMessageBox::selectable(this, "", m_license);
        m_current_box->setTextFormat(Qt::RichText);
        connect(m_current_box, &QMessageBox::finished, this, &InfoFrame::boxClosed);
        m_current_box->show();
    } else {
        m_current_box->setText(m_license);
    }
}

void InfoFrame::boxClosed([[maybe_unused]] int result)
{
    m_current_box = nullptr;
}

void InfoFrame::resetScroll()
{
    ui->scrollArea->horizontalScrollBar()->setValue(0);
    ui->scrollArea->verticalScrollBar()->setValue(0);
}
