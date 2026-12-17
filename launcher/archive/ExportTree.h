// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>

// The files an export could take, as a tree of folders with their sizes, and which of them the
// person leaves out. Knows nothing about the interface; scan() belongs on a worker thread.
class ExportTree {
   public:
    enum class State { None, Some, All };

    struct Node {
        QString name;
        int parent = -1;
        // Folders first, then files, each by name.
        QList<int> children;
        bool folder = false;
        // Goes along whatever is chosen: without it the export would not be an instance.
        bool locked = false;
        qint64 bytes = 0;
        int files = 0;
        qint64 chosenBytes = 0;
        int chosenFiles = 0;
    };

    // Every file under `root` but what `excluded` says no to (it gets paths relative to root, of files
    // and of folders). Folders with nothing in them are not there. Everything starts out chosen.
    static ExportTree scan(const QString& root, const std::function<bool(const QString&)>& excluded, const QSet<QString>& locked,
                           const std::atomic_bool* cancel = nullptr);

    // The root itself is node 0; an empty tree has no nodes.
    bool isEmpty() const { return m_nodes.isEmpty(); }
    const Node& at(int node) const { return m_nodes.at(node); }
    QString path(int node) const;
    // -1 when there is no such file or folder.
    int find(const QString& path) const;
    State state(int node) const;

    // Takes a file or a whole folder along, or leaves it out.
    void choose(int node, bool on);
    // What is left out, in as few paths as possible: a folder stands for everything in it.
    QStringList leftOut() const;
    // Whether one of those paths is this one or a folder above it.
    static bool covers(const QSet<QString>& leftOut, const QString& path);

   private:
    int fill(int parent, const QString& folder, const QString& relative, int depth, const std::function<bool(const QString&)>& excluded,
             const QSet<QString>& locked, const std::atomic_bool* cancel);
    void chooseBelow(int node, bool on);
    void addUp(int node);
    void collectLeftOut(int node, QStringList& out) const;

    QList<Node> m_nodes;
};
