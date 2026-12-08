#pragma once

#include <QString>

// Holds off App Nap on macOS (issue #40). While the main window is hidden, macOS can nap the app
// and slow the API and MCP listener down. An activity from NSProcessInfo prevents that; idle system
// sleep is still allowed. The header has no Objective-C types, so C++ sources can include it.
class AppNapActivity final
{
public:
    AppNapActivity() = default;
    ~AppNapActivity();
    AppNapActivity(const AppNapActivity &) = delete;
    AppNapActivity &operator=(const AppNapActivity &) = delete;

    // Starts the activity. Does nothing while one is active.
    void begin(const QString &reason);
    // Ends the activity. Does nothing while none is active.
    void end();
    bool active() const
    {
        return m_token != nullptr;
    }

private:
    // The retained activity token (id<NSObject>).
    void *m_token = nullptr;
};
