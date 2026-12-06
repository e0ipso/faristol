#pragma once

#include <QString>

// Mutation routes report the authenticated registration ID and settled result.
// Keep request data and backend error text out of this interface.
struct FaristolApiMutation {
    enum class Operation {
        CreateNote,
        UpdateNote,
        MoveNote,
        TrashNote,
        RestoreNote,
        CreateNotebook,
        UpdateNotebook,
        MoveNotebook,
        TrashNotebook,
        RestoreNotebook,
        UploadAttachment,
        DeleteAttachment,
    };
    enum class Outcome {
        Succeeded,
        Denied,
        Conflict,
        Failed
    };

    QString clientId;
    Operation operation;
    QString itemId;
    Outcome outcome;
};
