#include "AppNap.h"
#import <Foundation/Foundation.h>

// Compiled with ARC (src/CMakeLists.txt). The token moves into and out of m_token with bridge
// casts, which keep it retained while the activity runs.

AppNapActivity::~AppNapActivity()
{
    end();
}

void AppNapActivity::begin(const QString &reason)
{
    if (m_token)
        return;
    id<NSObject> token = [[NSProcessInfo processInfo] beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep reason:reason.toNSString()];
    m_token = (__bridge_retained void *)token;
}

void AppNapActivity::end()
{
    if (!m_token)
        return;
    id<NSObject> token = (__bridge_transfer id<NSObject>)m_token;
    m_token = nullptr;
    [[NSProcessInfo processInfo] endActivity:token];
}
