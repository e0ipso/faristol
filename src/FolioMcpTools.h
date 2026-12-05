#pragma once

#include <QJsonArray>
#include <QString>
#include <optional>

enum class FolioMcpRead {
    Notebooks,
    Contents,
    Note,
    Search,
};

struct FolioMcpTool {
    FolioMcpRead operation;
    const char *name;
    const char *description;
    const char *idArgument;

    bool paginated() const;
};

struct FolioMcpReadRequest {
    FolioMcpRead operation;
    QString id;
    QList<std::pair<QString, QString>> parameters;
};

QJsonArray folioMcpTools();
const FolioMcpTool *folioMcpTool(const QString &name);
std::optional<FolioMcpReadRequest> folioMcpToolRequest(const FolioMcpTool &tool, const QJsonObject &arguments);
