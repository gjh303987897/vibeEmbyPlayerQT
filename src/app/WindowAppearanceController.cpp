#include "app/WindowAppearanceController.h"

#include <QColor>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <QWindow>

#ifdef Q_OS_MACOS
#include "app/WindowAppearanceControllerMac.h"
#include <QQmlProperty>
#endif

#ifdef Q_OS_WIN
#include <dwmapi.h>
#include <windows.h>

namespace {
void refreshNonClientFrame(HWND hwnd, bool active)
{
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);

    // A focus change makes DWM recompute the caption state. Reproduce only
    // that non-client transition while leaving the real window focus intact.
    const auto activeState = active ? TRUE : FALSE;
    SendMessageW(hwnd, WM_NCACTIVATE, active ? FALSE : TRUE, 0);
    SendMessageW(hwnd, WM_NCACTIVATE, activeState, 0);

    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME);
    DwmFlush();
}
}
#endif

WindowAppearanceController::WindowAppearanceController(QObject* parent)
    : QObject(parent)
{
}

void WindowAppearanceController::attachWindow(QObject* window)
{
#ifdef Q_OS_MACOS
    m_macWindowObserver.reset();
#endif
    if (m_window) {
        disconnect(m_window, nullptr, this, nullptr);
    }

    m_window = qobject_cast<QQuickWindow*>(window);
    if (!m_window) {
        return;
    }

#if defined(Q_OS_MACOS)
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    const auto macExpandedFlags = Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint;
    if ((m_window->flags() & macExpandedFlags) != macExpandedFlags) {
        m_window->setFlags(m_window->flags() | macExpandedFlags);
    }
    QQmlProperty::write(m_window.data(), QStringLiteral("topPadding"), 0.0);
#endif
#endif

    connect(m_window, &QWindow::visibleChanged, this, [this](bool) {
        scheduleApply();
    });
    connect(m_window, &QWindow::visibilityChanged, this, [this](QWindow::Visibility) {
        scheduleApply();
    });
    connect(m_window, &QWindow::windowStateChanged, this, [this](Qt::WindowState) {
        scheduleApply();
    });
    connect(m_window, &QWindow::screenChanged, this, [this](QScreen*) {
        scheduleApply();
    });

    apply();
#ifdef Q_OS_MACOS
    m_macWindowObserver = observeMacWindowTransitions(m_window, this);
#endif
    scheduleApply();
}

void WindowAppearanceController::applyTheme(const QString& effectiveTheme)
{
    if (m_effectiveTheme == effectiveTheme) {
        return;
    }
    m_effectiveTheme = effectiveTheme;
    apply();
    scheduleApply();
}

bool WindowAppearanceController::startSystemMove()
{
    return m_window && m_window->startSystemMove();
}

void WindowAppearanceController::moveWindowBy(QPoint offset)
{
    if (m_window && m_window->visibility() == QWindow::Windowed && !offset.isNull()) {
        m_window->setPosition(m_window->position() + offset);
    }
}

QRect WindowAppearanceController::availableGeometry(QWindow* window) const
{
    return window && window->screen() ? window->screen()->availableGeometry() : QRect();
}

void WindowAppearanceController::attachChildWindow(QWindow* parent, QWindow* child)
{
#ifdef Q_OS_MACOS
    attachMacChildWindow(parent, child);
#else
    Q_UNUSED(parent);
    Q_UNUSED(child);
#endif
}

bool WindowAppearanceController::startSystemResize(int edges)
{
    if (!m_window) {
        return false;
    }
    return m_window->startSystemResize(Qt::Edges(edges));
}

void WindowAppearanceController::performTitleBarDoubleClick()
{
    if (!m_window) {
        return;
    }
#ifdef Q_OS_MACOS
    performMacTitleBarDoubleClick(m_window.data());
#else
    if (m_window->visibility() == QWindow::Maximized) {
        m_window->showNormal();
    } else if (m_window->visibility() != QWindow::FullScreen) {
        m_window->showMaximized();
    }
#endif
}

int WindowAppearanceController::titleBarLeftInset() const
{
    return m_titleBarLeftInset;
}

int WindowAppearanceController::unifiedTitleBarHeight() const
{
    return m_unifiedTitleBarHeight;
}

void WindowAppearanceController::updateTitleBarMetrics(int leftInset, int titleBarHeight)
{
    if (m_titleBarLeftInset == leftInset && m_unifiedTitleBarHeight == titleBarHeight) {
        return;
    }
    m_titleBarLeftInset = leftInset;
    m_unifiedTitleBarHeight = titleBarHeight;
    emit titleBarMetricsChanged();
}

void WindowAppearanceController::apply()
{
    if (!m_window) {
        return;
    }

    const auto darkMode = m_effectiveTheme != QStringLiteral("light");
    m_window->setColor(darkMode ? QColor(10, 10, 12) : QColor(242, 242, 247));
    if (auto* contentItem = m_window->contentItem()) {
        contentItem->update();
    }
    m_window->update();

#ifdef Q_OS_MACOS
    const auto metrics = applyMacWindowAppearance(m_window.data(), darkMode);
    updateTitleBarMetrics(metrics.leftInset, metrics.titleBarHeight);
#endif

#ifdef Q_OS_WIN
    const auto hwnd = reinterpret_cast<HWND>(m_window->winId());
    if (!hwnd) {
        return;
    }

    const DWM_WINDOW_CORNER_PREFERENCE cornerPreference = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd,
                          DWMWA_WINDOW_CORNER_PREFERENCE,
                          &cornerPreference,
                          sizeof(cornerPreference));

    const BOOL useDarkMode = darkMode ? TRUE : FALSE;
    const auto darkResult = DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDarkMode, sizeof(useDarkMode));
    if (FAILED(darkResult)) {
        constexpr DWORD legacyImmersiveDarkModeAttribute = 19;
        DwmSetWindowAttribute(hwnd, legacyImmersiveDarkModeAttribute, &useDarkMode, sizeof(useDarkMode));
    }

    const COLORREF borderColor = DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &borderColor, sizeof(borderColor));
    if (!(m_window->flags() & Qt::FramelessWindowHint)) {
        const COLORREF captionColor = darkMode ? RGB(15, 18, 23) : RGB(245, 247, 251);
        const COLORREF textColor = darkMode ? RGB(244, 247, 251) : RGB(21, 25, 34);
        DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &captionColor, sizeof(captionColor));
        DwmSetWindowAttribute(hwnd, DWMWA_TEXT_COLOR, &textColor, sizeof(textColor));
        refreshNonClientFrame(hwnd, m_window->isActive());
    }
#endif
}

void WindowAppearanceController::scheduleApply()
{
    if (!m_window) {
        return;
    }

    QTimer::singleShot(0, this, &WindowAppearanceController::apply);
    QTimer::singleShot(120, this, &WindowAppearanceController::apply);
#ifdef Q_OS_MACOS
    // Re-sample traffic-light metrics after macOS native fullscreen transitions settle.
    QTimer::singleShot(450, this, &WindowAppearanceController::apply);
#endif
}
