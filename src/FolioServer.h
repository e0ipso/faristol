#pragma once
#include <QHostAddress>
#include <QString>

class LibraryOperations;

struct FolioListenerSettings {
    QHostAddress address;
    quint16 port = 0;
};

struct FolioServerPaths {
    QString credentials;
    QString certificate;
    QString privateKey;
};

// The host supplies the listener implementation. It binds the requested endpoint and
// serves the injected library using the supplied persistent state.
class FolioServer
{
public:
    class Listener
    {
    public:
        virtual ~Listener() = default;
        // Return an empty string on success or an error with the listener stopped.
        virtual QString start(LibraryOperations &library, const FolioListenerSettings &settings, const FolioServerPaths &paths) = 0;
        virtual void stop() = 0;
    };

    // Both dependencies outlive the server. The host gives the server exclusive use
    // of its listener. Construct and use the server on the library's owning thread.
    FolioServer(LibraryOperations &library, Listener &listener, FolioListenerSettings settings, FolioServerPaths paths);
    ~FolioServer();
    FolioServer(const FolioServer &) = delete;
    FolioServer &operator=(const FolioServer &) = delete;

    QString start();
    void stop();
    bool isRunning() const;

private:
    LibraryOperations &library;
    Listener &listener;
    const FolioListenerSettings settings;
    const FolioServerPaths paths;
    bool running = false;
};
