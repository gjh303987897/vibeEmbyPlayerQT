#pragma once

class QQuickWindow;

struct MacTitleBarMetrics {
    int leftInset { 0 };
    int titleBarHeight { 0 };
};

MacTitleBarMetrics applyMacWindowAppearance(QQuickWindow* window, bool darkMode);
bool hasMacUnifiedToolbar(QQuickWindow* window);
void performMacTitleBarDoubleClick(QQuickWindow* window);
