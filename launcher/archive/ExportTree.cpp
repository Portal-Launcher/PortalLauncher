// SPDX-License-Identifier: GPL-3.0-only
#include "ExportTree.h"

#include <QCollator>
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <utility>

namespace {
// Deeper than any instance goes; a folder that links back to one above it would never end.
constexpr int kDeepest = 48;
}  // namespace

ExportTree ExportTree::scan(const QString& root, const std::function<bool(const QString&)>& excluded, const QSet<QString>& locked,
                            const std::atomic_bool* cancel)
{
    ExportTree tree;
    if (!QFileInfo(root).isDir())
        return tree;
    Node top;
    top.folder = true;
    tree.m_nodes.append(top);
    tree.fill(0, root, {}, 0, excluded, locked, cancel);
    return tree;
}

int ExportTree::fill(int parent, const QString& folder, const QString& relative, int depth,
                     const std::function<bool(const QString&)>& excluded,
                     const QSet<QString>& locked, const std::atomic_bool* cancel)
{
    QFileInfoList entries = QDir(folder).entryInfoList(QDir::Files | QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Hidden);
    // "2" before "10", as a person counts.
    QCollator order;
    order.setNumericMode(true);
    order.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(entries.begin(), entries.end(), [&order](const QFileInfo& a, const QFileInfo& b) {
        if (a.isDir() != b.isDir())
            return a.isDir();
        return order.compare(a.fileName(), b.fileName()) < 0;
    });
    for (const QFileInfo& entry : std::as_const(entries)) {
        if (cancel && cancel->load())
            break;
        const QString path = relative.isEmpty() ? entry.fileName() : relative + QLatin1Char('/') + entry.fileName();
        if (excluded && excluded(path))
            continue;
        Node node;
        node.name = entry.fileName();
        node.parent = parent;
        node.folder = entry.isDir();
        node.locked = locked.contains(path);
        if (!node.folder) {
            node.files = node.chosenFiles = 1;
            node.bytes = node.chosenBytes = entry.size();
        } else if (depth >= kDeepest) {
            continue;
        }
        const int index = static_cast<int>(m_nodes.size());
        m_nodes.append(node);
        if (node.folder && fill(index, entry.filePath(), path, depth + 1, excluded, locked, cancel) == 0) {
            // Nothing in it that could be packed. Whatever was added below it was empty too and is gone already.
            m_nodes.removeLast();
            continue;
        }
        m_nodes[parent].children.append(index);
    }
    addUp(parent);
    return m_nodes.at(parent).files;
}

QString ExportTree::path(int node) const
{
    QString out;
    for (int at = node; at > 0; at = m_nodes.at(at).parent)
        out = out.isEmpty() ? m_nodes.at(at).name : m_nodes.at(at).name + QLatin1Char('/') + out;
    return out;
}

int ExportTree::find(const QString& path) const
{
    if (m_nodes.isEmpty())
        return -1;
    int at = 0;
    for (const QString& name : path.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        int next = -1;
        for (const int child : m_nodes.at(at).children) {
            if (m_nodes.at(child).name == name)
                next = child;
        }
        if (next < 0)
            return -1;
        at = next;
    }
    return at;
}

ExportTree::State ExportTree::state(int node) const
{
    const Node& it = m_nodes.at(node);
    return it.chosenFiles == 0 ? State::None : it.chosenFiles == it.files ? State::All : State::Some;
}

void ExportTree::addUp(int node)
{
    Node& it = m_nodes[node];
    if (!it.folder)
        return;
    it.bytes = it.chosenBytes = 0;
    it.files = it.chosenFiles = 0;
    for (const int child : std::as_const(it.children)) {
        const Node& below = m_nodes.at(child);
        it.bytes += below.bytes;
        it.files += below.files;
        it.chosenBytes += below.chosenBytes;
        it.chosenFiles += below.chosenFiles;
    }
}

void ExportTree::chooseBelow(int node, bool on)
{
    if (!m_nodes.at(node).folder) {
        Node& file = m_nodes[node];
        const bool stays = on || file.locked;
        file.chosenFiles = stays ? 1 : 0;
        file.chosenBytes = stays ? file.bytes : 0;
        return;
    }
    const QList<int> children = m_nodes.at(node).children;
    for (const int child : children)
        chooseBelow(child, on);
    addUp(node);
}

void ExportTree::choose(int node, bool on)
{
    if (node < 0 || node >= m_nodes.size())
        return;
    chooseBelow(node, on);
    for (int at = m_nodes.at(node).parent; at >= 0; at = m_nodes.at(at).parent)
        addUp(at);
}

void ExportTree::collectLeftOut(int node, QStringList& out) const
{
    for (const int child : m_nodes.at(node).children) {
        const State is = state(child);
        if (is == State::None)
            out.append(path(child));
        else if (is == State::Some)
            collectLeftOut(child, out);
    }
}

QStringList ExportTree::leftOut() const
{
    QStringList out;
    if (!m_nodes.isEmpty())
        collectLeftOut(0, out);
    return out;
}

bool ExportTree::covers(const QSet<QString>& leftOut, const QString& path)
{
    if (leftOut.isEmpty())
        return false;
    QString at = path;
    while (!at.isEmpty()) {
        if (leftOut.contains(at))
            return true;
        const auto slash = at.lastIndexOf(QLatin1Char('/'));
        at = slash < 0 ? QString() : at.left(slash);
    }
    return false;
}
