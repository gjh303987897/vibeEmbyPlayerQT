#pragma once

#include <memory>

class QQuickWindow;
class QObject;
class QWindow;
class WindowAppearanceController;

struct MacTitleBarMetrics {
    int leftInset { 0 };
    int titleBarHeight { 0 };
};

MacTitleBarMetrics applyMacWindowAppearance(QQuickWindow* window, bool darkMode);
bool hasMacUnifiedToolbar(QQuickWindow* window);
void performMacTitleBarDoubleClick(QQuickWindow* window);
void attachMacChildWindow(QWindow* parent, QWindow* child);
std::unique_ptr<QObject> observeMacWindowTransitions(QQuickWindow* window, WindowAppearanceController* controller);
