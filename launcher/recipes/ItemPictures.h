// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QMutex>

#include <memory>

#include "RecipeBook.h"

namespace Recipes {

// The pictures of items as the game shows them in an inventory, drawn from the models and textures in the jars. Flat ones
// are their texture, blocks are turned like the game turns them. Safe to ask from several threads.
class ItemPictures {
   public:
    explicit ItemPictures(const QList<Part>& parts);
    ~ItemPictures();

    // `side` pixels wide and high. Nothing for an item that is drawn by a mod's own code.
    QImage picture(const QByteArray& thing, int side);

   private:
    struct Model {
        QJsonObject textures;
        QJsonArray elements;
        QJsonObject gui;
        bool flat = false;
    };
    class Jar;

    QByteArray file(const QByteArray& path);
    QJsonObject json(const QByteArray& path);
    QImage texture(const QByteArray& id);
    bool model(const QByteArray& id, Model* out);
    QByteArray itemModel(const QByteArray& item);
    QImage flat(const QByteArray& item, const Model& model, int side);
    QImage solid(const QByteArray& item, const Model& model, int side);
    QImage fluid(const QByteArray& thing, int side);

    // assets/<name> to the jars that have it.
    QHash<QByteArray, QList<std::shared_ptr<Jar>>> m_jars;
    QMutex m_lock;
    QHash<QByteArray, QJsonObject> m_models;
};

}  // namespace Recipes
