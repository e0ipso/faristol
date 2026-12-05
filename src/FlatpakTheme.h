#pragma once

#include <functional>

class QApplication;

void monitorFlatpakTheme(QApplication &app, std::function<void()> refreshIcons);
