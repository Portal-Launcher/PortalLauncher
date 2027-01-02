// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QUrl>

#include <functional>
#include <memory>

#include "PackPieces.h"
#include "net/RangeSink.h"
#include "tasks/Task.h"

// Gets the new version of a pack for an instance that has an older one, and fetches only what is not in the instance:
// the list at the end of the zip first, then the stretches with something new in them.
//
// It fails on any doubt, and quietly: whoever started it then downloads the pack whole, as if this had never been tried.
class PackPiecesTask : public Task {
    Q_OBJECT

   public:
    // `url` is the address the pack's site gave for this version. The pack ends up in `out`.
    PackPiecesTask(QUrl url, QString gameFolder, QString out);
    ~PackPiecesTask() override;

    bool abort() override;

    // Only over https, where the address the site gave is enough to know who is answering.
    static bool canAsk(const QUrl& url);

    // Smaller packs are fetched whole: two more questions take longer than the file.
    static constexpr qint64 SMALL = 2 * 1024 * 1024;

    // Only these of its files are wanted, whatever the size. What is put together then holds nothing else.
    using Pick = std::function<QList<PackPieces::Entry>(const QList<PackPieces::Entry>&)>;
    void only(Pick pick) { m_pick = std::move(pick); }

    // What really came in, and what the whole file would have been.
    qint64 received() const { return m_file->received; }
    qint64 whole() const { return m_file->size; }

   protected:
    void executeTask() override;

   private:
    void ask(const QList<PackPieces::Span>& spans, bool shown, std::function<void()> then);
    void askTail();
    void readTail();
    void plan(const QByteArray& list, const PackPieces::End& end);
    void fetch();
    void put();
    void runThen(Task* task, std::function<void()> then);

    QUrl m_url;
    QString m_gameFolder;
    QString m_out;
    QString m_parts;
    Pick m_pick;
    std::shared_ptr<Net::RangeSink::File> m_file = std::make_shared<Net::RangeSink::File>();
    std::shared_ptr<PackPieces::Plan> m_plan = std::make_shared<PackPieces::Plan>();
    qint64 m_tailFrom = 0;
    Task::Ptr m_step;
};
