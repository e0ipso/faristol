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

// Runs at most `limit` HTTP requests at once on a QNetworkAccessManager; the others wait in order.
// Use the queue on the thread that owns the manager.
class RequestQueue : public QObject
{
    Q_OBJECT
public:
    struct Call {
        QNetworkRequest request;
        QByteArray method;
        QByteArray body;
        // Optional. Runs once the reply exists, before any data arrives.
        std::function<void(QNetworkReply *)> started;
        // Runs once when the reply finishes, unless the call was canceled. The queue deletes the
        // reply later.
        std::function<void(QNetworkReply *)> finished;
        QPointer<QNetworkReply> reply;
        bool canceled = false;
    };
    using Handle = std::shared_ptr<Call>;

    RequestQueue(QNetworkAccessManager &network, int limit, QObject *parent = nullptr);

    Handle send(QNetworkRequest request,
                QByteArray method,
                QByteArray body,
                std::function<void(QNetworkReply *)> finished,
                std::function<void(QNetworkReply *)> started = {});
    // Drops the call: it leaves the queue, or its reply stops. Its callbacks do not run again.
    static void cancel(const Handle &call);
    void cancelAll();

private:
    void startQueued();

    QNetworkAccessManager &network;
    const int limit;
    QQueue<Handle> waiting;
    QList<Handle> running;
};
