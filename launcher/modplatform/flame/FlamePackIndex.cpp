// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2026 Trial97 <alexandru.tripon97@gmail.com>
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
 */

#include "FlamePackIndex.h"

#include "Json.h"
#include "modplatform/ModIndex.h"
#include "modplatform/flame/FlameAPI.h"

namespace Flame::Parse {
Result<> loadIndexedPack(ModPlatform::IndexedPack& pack, const QJsonObject& obj)
{
    TRY_INTO(pack.addonId, Json::requireInteger(obj, "id"))
    pack.provider = ModPlatform::ResourceProvider::FLAME;
    TRY_INTO(pack.name, Json::requireString(obj, "name"))
    TRY_INTO(pack.slug, Json::requireString(obj, "slug"))
    pack.websiteUrl = obj["links"].toObject()["websiteUrl"].toString("");
    pack.description = obj["summary"].toString("");

    QJsonObject logo = obj["logo"].toObject();
    pack.logoName = logo["title"].toString();
    pack.logoUrl = logo["thumbnailUrl"].toString();
    if (pack.logoUrl.isEmpty()) {
        pack.logoUrl = logo["url"].toString();
    }

    auto authors = obj["authors"].toArray();
    if (!authors.isEmpty()) {
        pack.authors.clear();
        for (auto authorIter : authors) {
            TRY_INTO(const auto& author, Json::requireObject(authorIter))
            ModPlatform::ModpackAuthor packAuthor;
            TRY_INTO(packAuthor.name, Json::requireString(author, "name"))
            TRY_INTO(packAuthor.url, Json::requireString(author, "url"))
            pack.authors.append(packAuthor);
        }
    }

    pack.resourceType = FlameAPI::getResourceType(obj["classId"].toInt(0));

    // Rich info; the search results and the single-mod endpoint share this shape
    if (obj.contains("downloadCount")) {
        pack.extraData.downloads = static_cast<qint64>(obj["downloadCount"].toDouble(-1));
    }
    if (obj.contains("dateCreated")) {
        pack.extraData.dateCreated = QDateTime::fromString(obj["dateCreated"].toString(), Qt::ISODateWithMs);
    }
    if (obj.contains("dateModified")) {
        pack.extraData.dateModified = QDateTime::fromString(obj["dateModified"].toString(), Qt::ISODateWithMs);
    }

    auto categories = obj["categories"].toArray();
    if (!categories.isEmpty()) {
        pack.extraData.categories.clear();
        for (auto c : categories) {
            if (auto name = c.toObject()["name"].toString(); !name.isEmpty()) {
                pack.extraData.categories.append(name);
            }
        }
    }

    auto screenshots = obj["screenshots"].toArray();
    if (!screenshots.isEmpty()) {
        pack.extraData.gallery.clear();
        for (auto s : screenshots) {
            auto shot = s.toObject();

            ModPlatform::GalleryImage image;
            image.url = shot["url"].toString();
            image.thumbnailUrl = shot["thumbnailUrl"].toString();
            if (image.thumbnailUrl.isEmpty()) {
                image.thumbnailUrl = image.url;
            }
            image.title = shot["title"].toString();
            image.description = shot["description"].toString();

            if (!image.url.isEmpty()) {
                pack.extraData.gallery.append(image);
            }
        }
    }

    pack.extraDataLoaded = false;

    auto linksObj = obj["links"].toObject();

    pack.extraData.issuesUrl = linksObj["issuesUrl"].toString();
    if (pack.extraData.issuesUrl.endsWith('/')) {
        pack.extraData.issuesUrl.chop(1);
    }

    pack.extraData.sourceUrl = linksObj["sourceUrl"].toString();
    if (pack.extraData.sourceUrl.endsWith('/')) {
        pack.extraData.sourceUrl.chop(1);
    }

    pack.extraData.wikiUrl = linksObj["wikiUrl"].toString();
    if (pack.extraData.wikiUrl.endsWith('/')) {
        pack.extraData.wikiUrl.chop(1);
    }

    if (!pack.extraData.body.isEmpty()) {
        pack.extraDataLoaded = true;
    }
    return {};
}
}  // namespace Flame::Parse
