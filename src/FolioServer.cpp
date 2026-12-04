#include "FolioServer.h"
#include <utility>

FolioServer::FolioServer(LibraryOperations &library, Listener &listener, FolioListenerSettings settings, FolioServerPaths paths)
    : library(library)
    , listener(listener)
    , settings(std::move(settings))
    , paths(std::move(paths))
{
}

FolioServer::~FolioServer()
{
    stop();
}

QString FolioServer::start()
{
    if (running)
        return {};
    const auto error = listener.start(library, settings, paths);
    running = error.isEmpty();
    return error;
}

void FolioServer::stop()
{
    if (running) {
        running = false;
        listener.stop();
    }
}

bool FolioServer::isRunning() const
{
    return running;
}
