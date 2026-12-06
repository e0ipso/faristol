#pragma once

#include <QJsonArray>
#include <QString>
#include <optional>

enum class FaristolMcpRead {
    Notebooks,
    Contents,
    Note,
    Search,
};

struct FaristolMcpTool {
    FaristolMcpRead operation;
    const char *name;
    const char *description;
    const char *idArgument;

    bool paginated() const;
};

struct FaristolMcpReadRequest {
    FaristolMcpRead operation;
    QString id;
    QList<std::pair<QString, QString>> parameters;
};

QJsonArray faristolMcpTools();
const FaristolMcpTool *faristolMcpTool(const QString &name);
std::optional<FaristolMcpReadRequest> faristolMcpToolRequest(const FaristolMcpTool &tool, const QJsonObject &arguments);
