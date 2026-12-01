#include "Api.h"

#include <QApplication>
#include <QDesktopServices>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtQuickTest/quicktest.h>

using namespace Qt::StringLiterals;

class ConnectedFixture : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int port READ port CONSTANT)
    Q_PROPERTY(QString handoff MEMBER handoff)
    Q_PROPERTY(QVariantMap lastWrite READ lastWrite)

public:
    ConnectedFixture()
    {
        if (!server.listen(QHostAddress::LocalHost))
            qFatal("Could not listen on loopback");
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (auto socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket, bytes = QByteArray()]() mutable {
                    bytes += socket->readAll();
                    const auto headerEnd = bytes.indexOf("\r\n\r\n");
                    if (headerEnd < 0)
                        return;
                    const auto headers = bytes.left(headerEnd).split('\n');
                    const auto request = headers.first().trimmed().split(' ');
                    const auto body = bytes.mid(headerEnd + 4);
                    for (const auto &header : headers) {
                        if (header.toLower().startsWith("content-length:") && body.size() < header.mid(15).trimmed().toInt())
                            return;
                    }
                    const auto [status, response] = respond(request.at(0), QUrl::fromEncoded(request.at(1)), body);
                    socket->write("HTTP/1.1 " + QByteArray::number(status) + (status == 200 ? " OK" : " Forbidden")
                                  + "\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(response.size())
                                  + "\r\nConnection: close\r\n\r\n" + response);
                    socket->disconnectFromHost();
                });
            }
        });
    }

    int port() const
    {
        return server.serverPort();
    }
    QVariantMap lastWrite() const
    {
        return written.toVariantMap();
    }

    Q_INVOKABLE void reset(QVariantMap note, QVariantMap overrides, QStringList omitted, bool forbidden)
    {
        stored = QJsonObject::fromVariantMap(note);
        secondNote = {};
        notebookTitle = u"Fixture notebook"_s;
        detailOverrides = QJsonObject::fromVariantMap(overrides);
        omittedFields = omitted;
        denyDetails = forbidden;
        written = {};
        handoff.clear();
    }

    Q_INVOKABLE void setSecondNote(QVariantMap note)
    {
        secondNote = QJsonObject::fromVariantMap(note);
    }

    Q_INVOKABLE void renameNotebook(const QString &title)
    {
        notebookTitle = title;
    }

    void setHandoff(const QUrl &url)
    {
        handoff = url.toString();
    }

private:
    std::pair<int, QByteArray> respond(const QByteArray &method, const QUrl &url, const QByteArray &body)
    {
        const auto path = url.path();
        if (path == u"/ping")
            return {200, "JoplinClipperServer"};
        const auto fields = QUrlQuery(url).queryItemValue(u"fields"_s).split(u',', Qt::SkipEmptyParts);
        const auto parent = stored.value(u"parent_id"_s).toString();
        QJsonObject response;
        if (path == u"/folders") {
            const QJsonArray folders{
                QJsonObject{{u"id"_s, parent}, {u"title"_s, notebookTitle}, {u"parent_id"_s, QString()}},
                QJsonObject{{u"id"_s, u"33333333333333333333333333333333"_s}, {u"title"_s, u"Unused notebook"_s}, {u"parent_id"_s, QString()}},
            };
            response = {{u"items"_s, folders}, {u"has_more"_s, false}};
        } else if (path == u"/notes") {
            auto summary = selectedFields(stored, fields);
            // The list and the detail carry distinct versions so a save using the list version fails.
            summary.insert(u"updated_time"_s, 1700000000000LL);
            QJsonArray notes{summary};
            if (!secondNote.isEmpty())
                notes.append(selectedFields(secondNote, fields));
            response = {{u"items"_s, notes}, {u"has_more"_s, false}};
        } else if (path == u"/notes/"_s + stored.value(u"id"_s).toString()) {
            if (method == "PUT") {
                written = QJsonDocument::fromJson(body).object();
                for (auto it = written.constBegin(); it != written.constEnd(); ++it)
                    stored.insert(it.key(), it.value());
                stored.insert(u"updated_time"_s, stored.value(u"updated_time"_s).toInteger() + 1);
                response = stored;
            } else {
                if (fields.contains(u"body"_s) && denyDetails)
                    return {403, R"({"error":"The body of a locked note cannot be read through the API"})"};
                response = selectedFields(stored, fields);
                if (fields.contains(u"body"_s)) {
                    for (auto it = detailOverrides.constBegin(); it != detailOverrides.constEnd(); ++it)
                        response.insert(it.key(), it.value());
                    for (const auto &field : omittedFields)
                        response.remove(field);
                }
            }
        } else if (method == "GET" && !secondNote.isEmpty() && path == u"/notes/"_s + secondNote.value(u"id"_s).toString()) {
            response = selectedFields(secondNote, fields);
        } else {
            return {403, R"({"error":"Unexpected fixture route"})"};
        }
        return {200, QJsonDocument(response).toJson(QJsonDocument::Compact)};
    }

    static QJsonObject selectedFields(const QJsonObject &note, const QStringList &requested)
    {
        // Joplin v3.7.24 uses this summary when the fields parameter is absent.
        const QStringList summary{u"id"_s, u"parent_id"_s, u"title"_s, u"deleted_time"_s};
        QJsonObject result;
        for (const auto &field : requested.isEmpty() ? summary : requested)
            result.insert(field, note.value(field));
        return result;
    }

    QTcpServer server;
    QJsonObject stored;
    QJsonObject secondNote;
    QString notebookTitle;
    QJsonObject detailOverrides;
    QStringList omittedFields;
    QJsonObject written;
    bool denyDetails = false;
    QString handoff;
};

class ConnectedSetup : public QObject
{
    Q_OBJECT

public Q_SLOTS:
    void qmlEngineAvailable(QQmlEngine *engine)
    {
        if (!settingsDir.isValid())
            qFatal("Could not create disposable Folio settings");
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settingsDir.path());
        QDesktopServices::setUrlHandler(u"joplin"_s, this, "openNote");
        engine->rootContext()->setContextProperty(u"service"_s, &service);
        engine->rootContext()->setContextProperty(u"fixture"_s, &fixture);
        engine->rootContext()->setContextProperty(u"mono"_s, u"monospace"_s);
    }

    void cleanupTestCase()
    {
        QDesktopServices::unsetUrlHandler(u"joplin"_s);
    }

    void openNote(const QUrl &url)
    {
        fixture.setHandoff(url);
    }

private:
    QTemporaryDir settingsDir;
    Api service;
    ConnectedFixture fixture;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setOrganizationName(u"Folio tests"_s);
    app.setOrganizationDomain(u"folio.test"_s);
    ConnectedSetup setup;
    return quick_test_main_with_setup(argc, argv, "folio_connected", nullptr, &setup);
}

#include "connectedtest.moc"
