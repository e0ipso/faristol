#pragma once
#include <QByteArray>
#include <QList>
#include <QNetworkRequest>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

// Runs the HTTP requests of one network source on its QNetworkAccessManager, at most `limit` at
// once. The other requests wait in the order they came. A canceled call leaves the queue, or its
// reply stops, and its callbacks do not run after that. Use the queue on the thread that owns the
// network access manager.
class RequestQueue : public QObject
{
    Q_OBJECT
public:
    // A request in the queue or running.
    struct Call {
        QNetworkRequest request;
        QByteArray method;
        QByteArray body;
        // Runs once the reply exists, before any data arrives, so a caller can read the reply as it
        // arrives. Optional.
        std::function<void(QNetworkReply *)> started;
        // Runs once when the reply finishes, unless the call was canceled. The queue deletes the
        // reply later.
        std::function<void(QNetworkReply *)> finished;
        QPointer<QNetworkReply> reply;
        bool canceled = false;
    };
    using Handle = std::shared_ptr<Call>;

    RequestQueue(QNetworkAccessManager &network, int limit, QObject *parent = nullptr);

    // Queues the request and starts it once fewer than `limit` requests run.
    Handle send(QNetworkRequest request,
                QByteArray method,
                QByteArray body,
                std::function<void(QNetworkReply *)> finished,
                std::function<void(QNetworkReply *)> started = {});
    // Drops the call: it leaves the queue, or its reply stops. Its callbacks do not run again.
    static void cancel(const Handle &call);
    // Cancels every call in the queue and every running call.
    void cancelAll();

private:
    void startQueued();

    QNetworkAccessManager &network;
    const int limit;
    QQueue<Handle> waiting;
    QList<Handle> running;
};
