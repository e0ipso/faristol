#include "RequestQueue.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <utility>

RequestQueue::RequestQueue(QNetworkAccessManager &network, int limit, QObject *parent)
    : QObject(parent)
    , network(network)
    , limit(limit)
{
}

RequestQueue::Handle RequestQueue::send(QNetworkRequest request,
                                        QByteArray method,
                                        QByteArray body,
                                        std::function<void(QNetworkReply *)> finished,
                                        std::function<void(QNetworkReply *)> started)
{
    auto call = std::make_shared<Call>();
    call->request = std::move(request);
    call->method = std::move(method);
    call->body = std::move(body);
    call->started = std::move(started);
    call->finished = std::move(finished);
    waiting.enqueue(call);
    startQueued();
    return call;
}

void RequestQueue::cancel(const Handle &call)
{
    if (!call)
        return;
    call->canceled = true;
    if (call->reply)
        call->reply->abort();
}

void RequestQueue::cancelAll()
{
    for (const auto &call : std::exchange(waiting, {}))
        call->canceled = true;
    // An aborted reply finishes at once and leaves `running`, so the loop reads a copy.
    for (const auto &call : QList<Handle>(running))
        cancel(call);
}

void RequestQueue::startQueued()
{
    while (running.size() < limit && !waiting.isEmpty()) {
        const auto call = waiting.dequeue();
        if (call->canceled)
            continue;
        running.append(call);
        auto *reply = call->method == "GET" ? network.get(call->request) : network.sendCustomRequest(call->request, call->method, call->body);
        call->reply = reply;
        connect(reply, &QNetworkReply::finished, this, [this, call, reply]() {
            reply->deleteLater();
            running.removeOne(call);
            // A canceled request answers nothing; an aborted reply finishes at once.
            if (!call->canceled)
                call->finished(reply);
            startQueued();
        });
        if (call->started)
            call->started(reply);
    }
}
